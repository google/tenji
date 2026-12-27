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

import 'subako_nlp/text_lattice/webcomponents/subako_nlp_text_lattice/subako-nlp-text-lattice';

import {
  DEFAULT_MODE,
  DemoMode,
  getModeSpec,
  ModeInputState,
  ModeSpec,
  parseDemoMode,
} from './mode_input_state';
import {
  buildThreeWayAlignment,
  buildTwoWayAlignment,
  EditsLike,
  EditSpan,
  extractEditSpans,
  parseWhitespaceDiagnostics,
  TrackSegment,
  WhitespaceDecision,
} from './tenji_alignment';

declare interface EmbindHandle {
  delete(): void;
}

declare interface WasmStatus extends EmbindHandle {
  readonly ok: boolean;
  readonly message: string;
}

declare interface WasmStatusOr<T> extends EmbindHandle {
  readonly ok: boolean;
  readonly status: WasmStatus;
  readonly value: T;
}

declare interface WasmIcuEdits extends EditsLike, EmbindHandle {}

declare interface WasmJapaneseToTenjiResult extends EmbindHandle {
  readonly sourceText: string;
  readonly normalizedText: string;
  readonly normalizationEdits: WasmIcuEdits;
  readonly hasNormalizationChanges: boolean;
  readonly spacedKana: string;
  readonly jaToKanaEdits: WasmIcuEdits;
  readonly tenji: string;
  readonly kanaToTenjiEdits: WasmIcuEdits;
  readonly jaToTenjiEdits: WasmIcuEdits;
  readonly sentenceText: string;
  readonly mcorpus: string;
  readonly latticeJson: string;
  readonly whitespaceDiagnostics: string;
}

declare interface WasmTextConversionResult extends EmbindHandle {
  readonly output: string;
  readonly edits: WasmIcuEdits;
  readonly supportedPrefixBytes: number;
}

declare interface WasmAlignedByteBuffer extends EmbindHandle {
  reserve(minCapacity: number): boolean;
  appendChunkPtr(ptr: number, len: number): boolean;
  size(): number;
}

declare interface WasmAlignedByteBufferConstructor {
  new (): WasmAlignedByteBuffer;
}

declare interface WasmTenjiEngine extends EmbindHandle {
  loadMecariModelFromBuffer(buffer: WasmAlignedByteBuffer): WasmStatus;
  loadWhitespaceModelFromBuffer(buffer: WasmAlignedByteBuffer): WasmStatus;
  loadPronAlignerFromBuffer(buffer: WasmAlignedByteBuffer): WasmStatus;
  hasMecariModel(): boolean;
  hasWhitespaceModel(): boolean;
  hasPronAligner(): boolean;
  isJapaneseToTenjiReady(): boolean;
  convertJapaneseToTenji(
    rawInput: string,
    fineGrainedAlignment: boolean,
    isMcorpus: boolean,
  ): WasmStatusOr<WasmJapaneseToTenjiResult>;
}

declare interface WasmTenjiEngineConstructor {
  new (): WasmTenjiEngine;
  convertKanaToTenji(kanaInput: string): WasmStatusOr<WasmTextConversionResult>;
  convertTenjiToHiragana(
    tenjiInput: string,
  ): WasmStatusOr<WasmTextConversionResult>;
}

declare interface TenjiWasmModule {
  HEAPU8: Uint8Array;
  AllocBuffer(size: number): number;
  FreeBuffer(ptr: number): void;
  AlignedByteBuffer: WasmAlignedByteBufferConstructor;
  TenjiWebDemoEngine: WasmTenjiEngineConstructor;
}

declare function loadTenjiWasm(options?: object): Promise<TenjiWasmModule>;

const MECARI_TENJI_FILENAME = 'mecari_tenji.bin';
const WHITESPACE_MODEL_FILENAME = 'ja_tenji_whitespace.bin';
const PRON_ALIGNER_FILENAME = 'mecari_pron_aligner.bin';
const MODELS_VERSION_FILENAME = 'version.json';
const MODEL_CACHE_PREFIX = 'tenji-models-';
const MODEL_CACHE_NAME = `${MODEL_CACHE_PREFIX}v2`;
const HEAD_TIMEOUT_MS = 3000;
const CACHED_GET_TIMEOUT_MS = 5000;
const HEAD_CACHE_TTL_MS = 30_000;
const NETWORK_BACKOFF_MS = 15_000;

interface CachedHeadEntry {
  readonly response: Response;
  readonly fetchedAtMs: number;
}

const recentHeadResponses = new Map<string, CachedHeadEntry>();
let modelNetworkFallbackUntilMs = 0;

const textEncoder = new TextEncoder();
const textDecoder = new TextDecoder();

function formatMegabytes(bytes: number): string {
  return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
}

function getValidatedModelsBaseUrl(): string | null {
  const params = new URLSearchParams(window.location.search);
  const raw = params.get('models_base_url');
  if (!raw) {
    return null;
  }
  const resolved = new URL(raw, window.location.href);
  if (resolved.protocol !== 'http:' && resolved.protocol !== 'https:') {
    throw new Error(
      `Unsupported protocol for models_base_url: ${resolved.protocol}`,
    );
  }
  const href = resolved.href;
  return href.endsWith('/') ? href : `${href}/`;
}

function resolveModelAssetUrl(filename: string): string {
  const customBase = getValidatedModelsBaseUrl();
  if (customBase !== null) {
    return new URL(filename, customBase).href;
  }
  return new URL(`models/${filename}`, window.location.href).href;
}

let modelCacheCleanupStarted = false;

async function openModelCache(): Promise<Cache | null> {
  if (typeof window === 'undefined' || !('caches' in window)) {
    return null;
  }
  try {
    const cacheStorage = window.caches;
    if (!cacheStorage) {
      return null;
    }
    if (!modelCacheCleanupStarted) {
      modelCacheCleanupStarted = true;
      void cacheStorage
        .keys()
        .then((keys) =>
          Promise.all(
            keys
              .filter(
                (key) =>
                  key.startsWith(MODEL_CACHE_PREFIX) &&
                  key !== MODEL_CACHE_NAME,
              )
              .map((key) => cacheStorage.delete(key)),
          ),
        )
        .catch(() => {});
    }
    return await cacheStorage.open(MODEL_CACHE_NAME);
  } catch {
    return null;
  }
}

function isCachedResponseFresh(
  cached: Response,
  headResp: Response,
  allowContentLengthMatch = false,
): boolean {
  const cachedEtag = cached.headers.get('ETag');
  const liveEtag = headResp.headers.get('ETag');
  if (cachedEtag !== null && liveEtag !== null) {
    return cachedEtag === liveEtag;
  }
  const cachedLastMod = cached.headers.get('Last-Modified');
  const liveLastMod = headResp.headers.get('Last-Modified');
  if (cachedLastMod !== null && liveLastMod !== null) {
    const cachedLen = cached.headers.get('Content-Length');
    const liveLen = headResp.headers.get('Content-Length');
    return (
      cachedLastMod === liveLastMod &&
      (cachedLen === null || liveLen === null || cachedLen === liveLen)
    );
  }
  if (
    allowContentLengthMatch &&
    cachedEtag === null &&
    liveEtag === null &&
    cachedLastMod === null &&
    liveLastMod === null
  ) {
    const cachedLen = cached.headers.get('Content-Length');
    const liveLen = headResp.headers.get('Content-Length');
    return cachedLen !== null && liveLen !== null && cachedLen === liveLen;
  }
  return false;
}

async function deleteCachedAsset(filename: string): Promise<void> {
  const cache = await openModelCache();
  if (cache === null) {
    return;
  }
  try {
    await cache.delete(resolveModelAssetUrl(filename));
  } catch {
    // Ignore CacheStorage deletion errors.
  }
}

class HttpStatusError extends Error {
  constructor(
    readonly status: number,
    message: string,
  ) {
    super(message);
  }
}

interface OpenedAssetResponse {
  readonly response: Response;
  readonly fromCache: boolean;
  readonly cacheDone: Promise<void>;
}

interface OpenAssetOptions {
  readonly optional?: boolean;
  readonly signal?: AbortSignal;
}

function isLoopbackUrl(url: string): boolean {
  try {
    const hostname = new URL(url).hostname;
    return (
      hostname === 'localhost' ||
      hostname === '127.0.0.1' ||
      hostname === '[::1]' ||
      hostname === '::1'
    );
  } catch {
    return false;
  }
}

function isOfflineForUrl(url: string): boolean {
  return navigator.onLine === false && !isLoopbackUrl(url);
}

function createAbortError(): Error {
  const err = new Error('Request aborted.');
  err.name = 'AbortError';
  return err;
}

function isAbortError(err: unknown): boolean {
  return (
    (err instanceof Error ||
      (typeof DOMException !== 'undefined' && err instanceof DOMException)) &&
    err.name === 'AbortError'
  );
}

async function fetchWithTimeout(
  url: string,
  init: RequestInit,
  timeoutMs: number,
  signal?: AbortSignal,
): Promise<Response> {
  if (signal?.aborted) {
    throw createAbortError();
  }
  if (typeof AbortController === 'undefined') {
    return fetch(url, init);
  }
  const timeoutController = new AbortController();
  const hasAbortSignalAny =
    typeof AbortSignal !== 'undefined' && typeof AbortSignal.any === 'function';
  let onExternalAbort: (() => void) | null = null;
  let fetchSignal: AbortSignal;
  if (signal !== undefined && hasAbortSignalAny) {
    fetchSignal = AbortSignal.any([timeoutController.signal, signal]);
  } else {
    if (signal !== undefined) {
      onExternalAbort = (): void => {
        timeoutController.abort();
      };
      signal.addEventListener('abort', onExternalAbort, {once: true});
    }
    fetchSignal = timeoutController.signal;
  }
  const timer = window.setTimeout(() => {
    timeoutController.abort();
  }, timeoutMs);
  const isHeadRequest = (init.method ?? 'GET').toUpperCase() === 'HEAD';
  let succeeded = false;
  try {
    const resp = await fetch(url, {...init, signal: fetchSignal});
    succeeded = true;
    return resp;
  } catch (err: unknown) {
    if (signal?.aborted) {
      throw createAbortError();
    }
    throw err;
  } finally {
    window.clearTimeout(timer);
    if ((!succeeded || isHeadRequest) && onExternalAbort !== null) {
      signal?.removeEventListener('abort', onExternalAbort);
    }
  }
}

function consumeRecentHeadResponse(url: string): Response | null {
  const recent = recentHeadResponses.get(url);
  if (recent === undefined) {
    return null;
  }
  recentHeadResponses.delete(url);
  if (Date.now() - recent.fetchedAtMs < HEAD_CACHE_TTL_MS) {
    return recent.response;
  }
  return null;
}

async function probeHeadResponse(
  url: string,
  cacheForReuse: boolean,
  signal?: AbortSignal,
): Promise<Response> {
  if (signal?.aborted) {
    throw createAbortError();
  }
  let resp: Response;
  try {
    resp = await fetchWithTimeout(
      url,
      {method: 'HEAD', cache: 'no-store'},
      HEAD_TIMEOUT_MS,
      signal,
    );
  } catch (err: unknown) {
    if (signal?.aborted) {
      throw createAbortError();
    }
    modelNetworkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
    recentHeadResponses.delete(url);
    throw err;
  }
  if (resp.ok) {
    modelNetworkFallbackUntilMs = 0;
    if (cacheForReuse) {
      recentHeadResponses.set(url, {response: resp, fetchedAtMs: Date.now()});
    }
  } else {
    if (resp.status >= 500 || resp.status === 429) {
      modelNetworkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
    }
    recentHeadResponses.delete(url);
  }
  return resp;
}

let onLiveAssetNetworkSuccess: (() => void) | null = null;

async function openAssetResponse(
  filename: string,
  options: OpenAssetOptions = {},
): Promise<OpenedAssetResponse> {
  const signal = options.signal;
  if (signal?.aborted) {
    throw createAbortError();
  }
  const url = resolveModelAssetUrl(filename);
  const allowContentLengthMatch = filename !== MODELS_VERSION_FILENAME;
  const cache = await openModelCache();
  if (signal?.aborted) {
    throw createAbortError();
  }
  let cached: Response | null = null;
  if (cache !== null) {
    try {
      cached = (await cache.match(url)) ?? null;
    } catch {
      cached = null;
    }
  }
  if (signal?.aborted) {
    throw createAbortError();
  }

  if (cached !== null) {
    if (isOfflineForUrl(url)) {
      return {
        response: cached,
        fromCache: true,
        cacheDone: Promise.resolve(),
      };
    }
    const recentHead = consumeRecentHeadResponse(url);
    if (recentHead !== null) {
      if (isCachedResponseFresh(cached, recentHead, allowContentLengthMatch)) {
        return {
          response: cached,
          fromCache: true,
          cacheDone: Promise.resolve(),
        };
      }
    } else if (Date.now() < modelNetworkFallbackUntilMs) {
      return {
        response: cached,
        fromCache: true,
        cacheDone: Promise.resolve(),
      };
    } else {
      try {
        const headResp = await probeHeadResponse(url, false, signal);
        if (headResp.ok) {
          if (
            isCachedResponseFresh(cached, headResp, allowContentLengthMatch)
          ) {
            return {
              response: cached,
              fromCache: true,
              cacheDone: Promise.resolve(),
            };
          }
        } else if (headResp.status >= 500 || headResp.status === 429) {
          return {
            response: cached,
            fromCache: true,
            cacheDone: Promise.resolve(),
          };
        }
      } catch {
        if (signal?.aborted) {
          throw createAbortError();
        }
        // Offline or timed out: serve the previously cached model response.
        return {
          response: cached,
          fromCache: true,
          cacheDone: Promise.resolve(),
        };
      }
    }
  } else if (
    options.optional &&
    (isOfflineForUrl(url) || Date.now() < modelNetworkFallbackUntilMs)
  ) {
    throw new Error(
      `Skipping optional model asset "${filename}" while offline.`,
    );
  }

  if (signal?.aborted) {
    throw createAbortError();
  }
  recentHeadResponses.delete(url);
  let response: Response;
  try {
    response =
      cached !== null || options.optional
        ? await fetchWithTimeout(
            url,
            {cache: 'no-store'},
            CACHED_GET_TIMEOUT_MS,
            signal,
          )
        : await fetch(url, {cache: 'no-store', signal});
  } catch (err: unknown) {
    if (signal?.aborted) {
      throw createAbortError();
    }
    modelNetworkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
    if (cached !== null) {
      return {
        response: cached,
        fromCache: true,
        cacheDone: Promise.resolve(),
      };
    }
    throw err;
  }
  if (signal?.aborted) {
    await response.body?.cancel().catch(() => {});
    throw createAbortError();
  }
  if (response.status !== 200) {
    if (response.status >= 500 || response.status === 429) {
      modelNetworkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
      if (cached !== null) {
        await response.body?.cancel().catch(() => {});
        return {
          response: cached,
          fromCache: true,
          cacheDone: Promise.resolve(),
        };
      }
    }
    await response.body?.cancel().catch(() => {});
    const statusDetail = response.statusText
      ? `${response.status} (${response.statusText})`
      : `${response.status}`;
    throw new HttpStatusError(
      response.status,
      `Model asset "${filename}" was not found at ${url} (HTTP ${statusDetail}).`,
    );
  }
  modelNetworkFallbackUntilMs = 0;
  onLiveAssetNetworkSuccess?.();
  const cacheDone =
    cache !== null && !response.redirected
      ? cache.put(url, response.clone()).catch((err: unknown) => {
          if (!signal?.aborted && !isAbortError(err)) {
            console.warn(`Failed to cache model asset "${filename}":`, err);
          }
        })
      : Promise.resolve();
  return {response, fromCache: false, cacheDone};
}

function readJsonStringField(
  obj: Record<string, unknown>,
  key: string,
): string {
  const val = obj[key];
  return typeof val === 'string' ? val.trim() : '';
}

async function fetchModelsVersionLabel(): Promise<string | null> {
  try {
    const {response, cacheDone} = await openAssetResponse(
      MODELS_VERSION_FILENAME,
      {optional: true},
    );
    const parsed: unknown = await response.json();
    await cacheDone;
    if (typeof parsed !== 'object' || parsed === null) {
      return null;
    }
    const obj = parsed as Record<string, unknown>;
    const single = readJsonStringField(obj, 'version');
    if (single.length > 0) {
      return single;
    }
    const mecariVer = readJsonStringField(obj, 'mecari');
    const tenjiVer = readJsonStringField(obj, 'tenji');
    if (mecariVer.length > 0 && tenjiVer.length > 0) {
      return mecariVer === tenjiVer
        ? mecariVer
        : `mecari ${mecariVer} · tenji ${tenjiVer}`;
    }
    if (mecariVer.length > 0) {
      return mecariVer;
    }
    if (tenjiVer.length > 0) {
      return tenjiVer;
    }
    return null;
  } catch {
    return null;
  }
}

function registerServiceWorker(): void {
  if (!window.isSecureContext || !('serviceWorker' in navigator)) {
    return;
  }
  void navigator.serviceWorker.register('./sw.js').catch(() => {});
}

function setupTooltipAnchor(anchor: HTMLElement): void {
  const tooltip = anchor.querySelector<HTMLElement>('.tenji-tooltip');
  const clampToViewport = (): void => {
    if (!tooltip) {
      return;
    }
    tooltip.style.setProperty('--tooltip-shift-x', '0px');
    const rect = tooltip.getBoundingClientRect();
    if (rect.width === 0) {
      return;
    }
    const margin = 8;
    let shiftX = 0;
    if (rect.left < margin) {
      shiftX = margin - rect.left;
    } else if (rect.right > window.innerWidth - margin) {
      shiftX = window.innerWidth - margin - rect.right;
    }
    if (shiftX !== 0) {
      tooltip.style.setProperty('--tooltip-shift-x', `${Math.round(shiftX)}px`);
    }
  };
  anchor.addEventListener('pointerenter', clampToViewport);
  anchor.addEventListener('focusin', clampToViewport);
  anchor.addEventListener('keydown', (event: KeyboardEvent) => {
    if (event.key === 'Escape') {
      anchor.classList.add('is-dismissed');
    }
  });
  anchor.addEventListener('pointerleave', () => {
    anchor.classList.remove('is-dismissed');
  });
  anchor.addEventListener('focusout', () => {
    anchor.classList.remove('is-dismissed');
  });
}

const CHUNK_SCRATCH_BYTES = 256 * 1024;
const MAX_RESERVE_HINT_BYTES = 128 * 1024 * 1024;

function parseReserveHintBytes(response: Response): number {
  const contentLengthHeader = response.headers.get('Content-Length');
  if (contentLengthHeader === null || contentLengthHeader.trim() === '') {
    return 0;
  }
  const parsed = Number(contentLengthHeader);
  if (
    !Number.isInteger(parsed) ||
    parsed <= 0 ||
    parsed > MAX_RESERVE_HINT_BYTES
  ) {
    return 0;
  }
  return parsed;
}

async function readResponseToAlignedBuffer(
  wasmModule: TenjiWasmModule,
  response: Response,
  label: string,
  progress: ProgressPresenter,
  fromCache = false,
  signal?: AbortSignal,
): Promise<WasmAlignedByteBuffer> {
  if (signal?.aborted) {
    await response.body?.cancel().catch(() => {});
    throw createAbortError();
  }
  const scratchPtr = wasmModule.AllocBuffer(CHUNK_SCRATCH_BYTES);
  if (!scratchPtr) {
    await response.body?.cancel().catch(() => {});
    throw new Error(
      `Out of WebAssembly memory allocating ${CHUNK_SCRATCH_BYTES} bytes.`,
    );
  }
  let buffer: WasmAlignedByteBuffer | null = null;
  let keepBuffer = false;
  let bodyConsumed = false;
  try {
    buffer = new wasmModule.AlignedByteBuffer();
    const activeBuffer = buffer;
    const hint = parseReserveHintBytes(response);
    if (hint > 0) {
      activeBuffer.reserve(hint);
    }
    bodyConsumed = true;
    await readResponseWithProgress(
      response,
      label,
      progress,
      (chunk) => {
        for (let off = 0; off < chunk.byteLength; off += CHUNK_SCRATCH_BYTES) {
          const end = Math.min(off + CHUNK_SCRATCH_BYTES, chunk.byteLength);
          const slice = chunk.subarray(off, end);
          wasmModule.HEAPU8.set(slice, scratchPtr);
          if (!activeBuffer.appendChunkPtr(scratchPtr, slice.byteLength)) {
            throw new Error(
              `Out of WebAssembly memory while loading ${label}.`,
            );
          }
        }
      },
      fromCache,
      signal,
    );
    keepBuffer = true;
    return activeBuffer;
  } finally {
    wasmModule.FreeBuffer(scratchPtr);
    if (!keepBuffer && buffer !== null) {
      buffer.delete();
    }
    if (!bodyConsumed) {
      await response.body?.cancel().catch(() => {});
    }
  }
}

function checkWasmStatus(status: WasmStatus, context: string): void {
  try {
    if (!status.ok) {
      throw new Error(`${context}: ${status.message}`);
    }
  } finally {
    status.delete();
  }
}

interface ProgressPresenter {
  show(message: string, fraction: number | null): void;
  setReady(modeSpec: ModeSpec): void;
}

async function readResponseWithProgress(
  response: Response,
  label: string,
  progress: ProgressPresenter,
  onChunk: (chunk: Uint8Array) => void,
  fromCache = false,
  signal?: AbortSignal,
): Promise<void> {
  if (signal?.aborted) {
    await response.body?.cancel().catch(() => {});
    throw createAbortError();
  }
  const contentEncoding = (response.headers.get('Content-Encoding') ?? '')
    .trim()
    .toLowerCase();
  const isEncodedStream =
    contentEncoding.length > 0 && contentEncoding !== 'identity';
  const contentLengthHeader = response.headers.get('Content-Length');
  const totalBytes =
    !isEncodedStream &&
    contentLengthHeader !== null &&
    contentLengthHeader.trim() !== ''
      ? Number(contentLengthHeader)
      : 0;
  const hasValidTotal = Number.isInteger(totalBytes) && totalBytes > 0;
  const verb = fromCache ? 'Loading cached' : 'Downloading';

  if (!response.body) {
    progress.show(`${verb} ${label}…`, null);
    const buf = new Uint8Array(await response.arrayBuffer());
    if (signal?.aborted) {
      throw createAbortError();
    }
    onChunk(buf);
    return;
  }

  const reader = response.body.getReader();
  const onAbort = (): void => {
    void reader.cancel().catch(() => {});
  };
  signal?.addEventListener('abort', onAbort, {once: true});
  let receivedBytes = 0;
  progress.show(
    hasValidTotal
      ? `${verb} ${label}… ${formatMegabytes(0)} / ${formatMegabytes(
          totalBytes,
        )} (0%)`
      : `${verb} ${label}…`,
    hasValidTotal ? 0 : null,
  );

  try {
    while (true) {
      if (signal?.aborted) {
        throw createAbortError();
      }
      const {done, value} = await reader.read();
      if (signal?.aborted) {
        throw createAbortError();
      }
      if (done) {
        break;
      }
      if (value && value.byteLength > 0) {
        receivedBytes += value.byteLength;
        onChunk(value);
        if (hasValidTotal && receivedBytes <= totalBytes) {
          const fraction = Math.min(1, receivedBytes / totalBytes);
          const pct = Math.round(fraction * 100);
          progress.show(
            `${verb} ${label}… ${formatMegabytes(receivedBytes)} / ${formatMegabytes(
              totalBytes,
            )} (${pct}%)`,
            fraction,
          );
        } else {
          progress.show(
            `${verb} ${label}… ${formatMegabytes(receivedBytes)}`,
            null,
          );
        }
      }
    }
  } catch (err: unknown) {
    await reader.cancel().catch(() => {});
    if (signal?.aborted) {
      throw createAbortError();
    }
    throw err;
  } finally {
    signal?.removeEventListener('abort', onAbort);
  }
}

function createNormalizationTableElements(
  doc: Document,
): [HTMLTableElement, HTMLTableRowElement, HTMLTableRowElement] {
  const table = doc.createElement('table');
  table.classList.add('tenji-norm-table');

  const rowOriginal = doc.createElement('tr');
  const thOrig = doc.createElement('th');
  thOrig.scope = 'row';
  thOrig.classList.add('tenji-norm-table__row-header');
  thOrig.textContent = 'Original';
  rowOriginal.appendChild(thOrig);

  const rowNormalized = doc.createElement('tr');
  const thNorm = doc.createElement('th');
  thNorm.scope = 'row';
  thNorm.classList.add('tenji-norm-table__row-header');
  thNorm.textContent = 'Normalized';
  rowNormalized.appendChild(thNorm);

  table.appendChild(rowOriginal);
  table.appendChild(rowNormalized);
  return [table, rowOriginal, rowNormalized];
}

function renderNormalizationAlignmentFromSpans(
  inputUtf8: Uint8Array,
  editSpans: readonly EditSpan[],
  outputUtf8: Uint8Array,
  container: HTMLElement,
): void {
  const doc = container.ownerDocument;
  const wrapper = doc.createElement('div');
  wrapper.classList.add('tenji-norm-stack');

  let [table, rowOriginal, rowNormalized] =
    createNormalizationTableElements(doc);

  const addUnchanged = (utf8: Uint8Array): void => {
    const newlineIndex = utf8.findIndex((c) => c === 10 /* \n */);
    if (newlineIndex !== -1) {
      if (newlineIndex !== 0) {
        const td = doc.createElement('td');
        td.rowSpan = 2;
        td.classList.add('tenji-norm-table__unchanged');
        td.textContent = textDecoder.decode(utf8.subarray(0, newlineIndex));
        rowOriginal.appendChild(td);
      }
      wrapper.appendChild(table);
      [table, rowOriginal, rowNormalized] =
        createNormalizationTableElements(doc);
      if (newlineIndex + 1 !== utf8.length) {
        addUnchanged(utf8.subarray(newlineIndex + 1));
      }
    } else {
      const td = doc.createElement('td');
      td.rowSpan = 2;
      td.classList.add('tenji-norm-table__unchanged');
      td.textContent = textDecoder.decode(utf8);
      rowOriginal.appendChild(td);
    }
  };

  for (const span of editSpans) {
    if (span.hasChange) {
      const origTd = doc.createElement('td');
      origTd.classList.add('tenji-norm-table__changed-orig');
      origTd.textContent = textDecoder.decode(
        inputUtf8.subarray(span.sourceIndex, span.sourceIndex + span.oldLength),
      );
      const normTd = doc.createElement('td');
      normTd.classList.add('tenji-norm-table__changed-norm');
      normTd.textContent = textDecoder.decode(
        outputUtf8.subarray(
          span.destinationIndex,
          span.destinationIndex + span.newLength,
        ),
      );
      rowOriginal.appendChild(origTd);
      rowNormalized.appendChild(normTd);
    } else {
      addUnchanged(
        inputUtf8.subarray(span.sourceIndex, span.sourceIndex + span.oldLength),
      );
    }
  }
  wrapper.appendChild(table);
  container.replaceChildren(wrapper);
}

function renderWhitespaceDecisions(
  decisions: readonly WhitespaceDecision[],
  container: HTMLElement,
): void {
  const doc = container.ownerDocument;
  if (decisions.length === 0) {
    const emptyMsg = doc.createElement('p');
    emptyMsg.className = 'tenji-ws-empty';
    emptyMsg.textContent =
      'No candidate word boundaries required MaxEnt whitespace evaluation for this input.';
    container.replaceChildren(emptyMsg);
    return;
  }

  const fragment = doc.createDocumentFragment();
  for (const decision of decisions) {
    const item = doc.createElement('div');
    item.className = 'tenji-ws-item';

    const header = doc.createElement('div');
    header.className = 'tenji-ws-item__header';

    const badge = doc.createElement('span');
    badge.className = `tenji-ws-badge ${
      decision.inserted ? 'tenji-ws-badge--yes' : 'tenji-ws-badge--no'
    }`;
    badge.textContent = decision.inserted ? '✔ Insert space' : '✘ No space';
    header.appendChild(badge);

    const target = doc.createElement('span');
    target.className = 'tenji-ws-target';
    target.textContent = `before 「${decision.target}」`;
    header.appendChild(target);

    if (decision.classes.length > 0) {
      const scores = doc.createElement('span');
      scores.className = 'tenji-ws-scores';
      scores.textContent = decision.classes
        .map((c) => `${c.className}=${c.totalScore} (bias=${c.bias})`)
        .join(' · ');
      header.appendChild(scores);
    }
    item.appendChild(header);

    const activeClass =
      decision.classes.find((c) => c.features.length > 0) ??
      decision.classes[0];
    if (activeClass && activeClass.features.length > 0) {
      const featuresWrap = doc.createElement('div');
      featuresWrap.className = 'tenji-ws-features';
      for (const feat of activeClass.features.slice(0, 12)) {
        const chip = doc.createElement('span');
        chip.className = 'tenji-ws-chip';
        chip.appendChild(doc.createTextNode(feat.name));
        const weight = doc.createElement('span');
        weight.className = 'tenji-ws-chip__weight';
        weight.textContent = feat.weight;
        chip.appendChild(weight);
        featuresWrap.appendChild(chip);
      }
      item.appendChild(featuresWrap);
    }

    if (decision.note.length > 0) {
      const note = doc.createElement('p');
      note.className = 'tenji-ws-note';
      note.textContent = decision.note;
      item.appendChild(note);
    }

    fragment.appendChild(item);
  }

  container.replaceChildren(fragment);
}

async function copyTextToClipboard(text: string): Promise<void> {
  if (navigator.clipboard && navigator.clipboard.writeText) {
    try {
      await navigator.clipboard.writeText(text);
      return;
    } catch {
      // Fall back to `execCommand('copy')` when the Async Clipboard API is
      // unavailable or blocked (e.g. unfocused headless/embedded document).
    }
  }
  const temp = document.createElement('textarea');
  temp.value = text;
  temp.setAttribute('readonly', 'true');
  temp.style.position = 'fixed';
  temp.style.opacity = '0';
  document.body.appendChild(temp);
  try {
    temp.select();
    if (!document.execCommand('copy')) {
      throw new Error('Clipboard copy was rejected by the browser.');
    }
  } finally {
    document.body.removeChild(temp);
  }
}

interface CachedInternalsData {
  readonly isMcorpus: boolean;
  readonly sourceText: string;
  readonly normalizedText: string;
  readonly hasNormalizationChanges: boolean;
  readonly normEditSpans: readonly EditSpan[];
  readonly normChangeCount: number;
  readonly sentenceText: string;
  readonly mcorpus: string;
  readonly latticeJson: string;
  readonly whitespaceDecisions: readonly WhitespaceDecision[];
}

function getSelectedMode(form: HTMLFormElement): DemoMode {
  const checked = form.querySelector<HTMLInputElement>(
    'input[type="radio"][name="mode"]:checked',
  );
  return parseDemoMode(checked?.value) ?? DEFAULT_MODE;
}

function setSelectedMode(form: HTMLFormElement, mode: DemoMode): void {
  const radios = form.querySelectorAll<HTMLInputElement>(
    'input[type="radio"][name="mode"]',
  );
  for (const radio of Array.from(radios)) {
    radio.checked = radio.value === mode;
  }
}

function populateStateFromUrl(
  form: HTMLFormElement,
  mcorpusCheckbox: HTMLInputElement,
  fineAlignCheckbox: HTMLInputElement,
  showKanaCheckbox: HTMLInputElement,
  highlightSpacesCheckbox: HTMLInputElement,
): {
  mode: DemoMode;
  hasExplicitModeParam: boolean;
  explicitInput: string | undefined;
  showInternals: boolean;
} {
  const params = new URLSearchParams(window.location.search);
  const parsedMode = parseDemoMode(params.get('mode'));
  const hasExplicitModeParam = parsedMode !== null;
  const mode: DemoMode = parsedMode ?? DEFAULT_MODE;
  setSelectedMode(form, mode);

  const explicitInput = params.has('input')
    ? (params.get('input') ?? '')
    : undefined;

  mcorpusCheckbox.checked = params.get('format') === 'mcorpus';

  const coarseParam = params.get('coarse');
  fineAlignCheckbox.checked = coarseParam !== '1' && coarseParam !== 'true';

  const kanaParam = params.get('kana');
  const hideKanaParam = params.get('hide_kana');
  showKanaCheckbox.checked =
    kanaParam !== '0' &&
    kanaParam !== 'false' &&
    hideKanaParam !== '1' &&
    hideKanaParam !== 'true';

  const spacesParam = params.get('spaces');
  highlightSpacesCheckbox.checked =
    spacesParam === '1' || spacesParam === 'true';

  const internalsParam = params.get('internals');
  const showInternals = internalsParam === '1' || internalsParam === 'true';

  return {
    mode,
    hasExplicitModeParam,
    explicitInput,
    showInternals,
  };
}

function syncUrlFromState(
  mode: DemoMode,
  inputValue: string,
  isMcorpus: boolean,
  fineGrained: boolean,
  showKana: boolean,
  highlightSpaces: boolean,
  showInternals: boolean,
): void {
  const existingParams = new URLSearchParams(window.location.search);
  const nextParams = new URLSearchParams();

  const modelsBaseUrl = existingParams.get('models_base_url');
  if (modelsBaseUrl) {
    nextParams.set('models_base_url', modelsBaseUrl);
  }

  if (mode !== DEFAULT_MODE) {
    nextParams.set('mode', mode);
  }

  const modeDefault = getModeSpec(mode).defaultSample;
  if (inputValue !== modeDefault) {
    nextParams.set('input', inputValue);
  }

  if (isMcorpus) {
    nextParams.set('format', 'mcorpus');
  }
  if (!fineGrained) {
    nextParams.set('coarse', '1');
  }
  if (!showKana) {
    nextParams.set('kana', '0');
  }
  if (highlightSpaces) {
    nextParams.set('spaces', '1');
  }
  if (showInternals) {
    nextParams.set('internals', '1');
  }

  const query = nextParams.toString();
  const nextUrl = query
    ? `${window.location.pathname}?${query}${window.location.hash}`
    : `${window.location.pathname}${window.location.hash}`;
  history.replaceState(null, '', nextUrl);
}

function requireElement<T extends Element>(
  selector: string,
  ctor: new (...args: never[]) => T,
): T {
  const el = document.querySelector(selector);
  if (!(el instanceof ctor)) {
    throw new Error(`Required DOM element not found: ${selector}`);
  }
  return el;
}

window.addEventListener('DOMContentLoaded', async () => {
  const form = requireElement('#input-form', HTMLFormElement);
  const inputLabel = requireElement('#input-form-label', HTMLLabelElement);
  const inputTextArea = requireElement('#input-form-text', HTMLTextAreaElement);
  const clearInputBtn = requireElement('#clear-input-btn', HTMLButtonElement);
  const constraintsBar = requireElement('#constraints-bar', HTMLElement);
  const mcorpusCheckbox = requireElement(
    '#mcorpus-input-checkbox',
    HTMLInputElement,
  );
  const mcorpusHelperBar = requireElement('#mcorpus-helper-bar', HTMLElement);
  const mcorpusPlaceholder =
    inputTextArea.dataset['mcorpusPlaceholder'] ?? inputTextArea.placeholder;
  const modeHelpBtn = requireElement('#mode-help-btn', HTMLButtonElement);
  const modeHelpDialog = requireElement('#mode-help-dialog', HTMLDialogElement);
  const modeHelpCloseBtn = requireElement(
    '#mode-help-close-btn',
    HTMLButtonElement,
  );

  const progressBar = requireElement(
    '#loading-progress-bar',
    HTMLProgressElement,
  );
  const loadingStatusDot = requireElement('#loading-status-dot', HTMLElement);
  const loadingStatusText = requireElement('#loading-status-text', HTMLElement);
  const modelsVersionBadge = requireElement(
    '#models-version-badge',
    HTMLElement,
  );
  const activeModeBadge = requireElement('#active-mode-badge', HTMLElement);
  const errorBanner = requireElement('#error-banner', HTMLElement);
  let modelsVersionLabel: string | null = null;

  const outputSection = requireElement('#output-section', HTMLElement);
  const outputToolbar = requireElement('#output-toolbar', HTMLElement);
  const outputCardTitle = requireElement('#output-card-title', HTMLElement);
  const outputBody = requireElement('#output-body', HTMLElement);
  const primaryOutput = requireElement('#primary-output', HTMLElement);
  const outputNote = requireElement('#output-note', HTMLElement);

  const fineAlignAnchor = requireElement(
    '#fine-align-tooltip-anchor',
    HTMLElement,
  );
  const fineAlignControl = requireElement('#fine-align-control', HTMLElement);
  const fineAlignCheckbox = requireElement(
    '#fine-align-checkbox',
    HTMLInputElement,
  );

  const showKanaAnchor = requireElement(
    '#show-kana-tooltip-anchor',
    HTMLElement,
  );
  const showKanaControl = requireElement('#show-kana-control', HTMLElement);
  const showKanaCheckbox = requireElement(
    '#show-kana-checkbox',
    HTMLInputElement,
  );

  const highlightSpacesAnchor = requireElement(
    '#highlight-spaces-tooltip-anchor',
    HTMLElement,
  );
  const highlightSpacesCheckbox = requireElement(
    '#highlight-spaces-checkbox',
    HTMLInputElement,
  );

  const copyOutputBtn = requireElement('#copy-output-btn', HTMLButtonElement);
  const copyKanaBtn = requireElement('#copy-kana-btn', HTMLButtonElement);
  const spacedKanaRow = requireElement('#spaced-kana-row', HTMLElement);
  const spacedKanaOutput = requireElement('#spaced-kana-output', HTMLElement);
  const sourceAlignLabel = requireElement('#source-align-label', HTMLElement);
  const sourceAlignOutput = requireElement('#source-align-output', HTMLElement);

  const internalsBar = requireElement('#internals-bar', HTMLElement);
  const internalsToggleBtn = requireElement(
    '#internals-toggle-btn',
    HTMLButtonElement,
  );
  const internalsSummary = requireElement('#internals-summary', HTMLElement);
  const internalsCtaLabel = requireElement('#internals-cta-label', HTMLElement);
  const internalsPanel = requireElement('#internals-panel', HTMLElement);
  const normalizationSection = requireElement(
    '#normalization-section',
    HTMLElement,
  );
  const normalizationOutput = requireElement(
    '#normalization-output',
    HTMLElement,
  );
  const mcorpusOutputSection = requireElement(
    '#mcorpus-output-section',
    HTMLElement,
  );
  const mcorpusRow = requireElement('#mcorpus-row', HTMLElement);
  const mcorpusOutput = requireElement('#mcorpus-output', HTMLElement);
  const copyMcorpusBtn = requireElement('#copy-mcorpus-btn', HTMLButtonElement);
  const sentenceTextRow = requireElement('#sentence-text-row', HTMLElement);
  const sentenceTextOutput = requireElement(
    '#sentence-text-output',
    HTMLElement,
  );
  const copySentenceTextBtn = requireElement(
    '#copy-sentence-text-btn',
    HTMLButtonElement,
  );
  const latticeSection = requireElement('#lattice-section', HTMLElement);
  const mecariLatticeEl = requireElement('#mecari-lattice', HTMLElement);
  const whitespaceSection = requireElement('#whitespace-section', HTMLElement);
  const whitespaceSubtitle = requireElement(
    '#whitespace-subtitle',
    HTMLElement,
  );
  const whitespaceOutput = requireElement('#whitespace-output', HTMLElement);

  setupTooltipAnchor(fineAlignAnchor);
  setupTooltipAnchor(showKanaAnchor);
  setupTooltipAnchor(highlightSpacesAnchor);

  modeHelpBtn.addEventListener('click', () => {
    if (!modeHelpDialog.open) {
      modeHelpDialog.showModal();
    }
  });
  modeHelpCloseBtn.addEventListener('click', () => {
    modeHelpDialog.close();
  });
  modeHelpDialog.addEventListener('click', (event: MouseEvent) => {
    const rect = modeHelpDialog.getBoundingClientRect();
    const clickedOutside =
      event.clientX < rect.left ||
      event.clientX > rect.right ||
      event.clientY < rect.top ||
      event.clientY > rect.bottom;
    if (clickedOutside) {
      modeHelpDialog.close();
    }
  });

  const initialUrlState = populateStateFromUrl(
    form,
    mcorpusCheckbox,
    fineAlignCheckbox,
    showKanaCheckbox,
    highlightSpacesCheckbox,
  );
  const inputState = new ModeInputState(
    initialUrlState.mode,
    initialUrlState.explicitInput,
  );
  inputTextArea.value = inputState.currentInput;
  let hasExplicitModeSelection = initialUrlState.hasExplicitModeParam;
  let hasExplicitInputSelection = initialUrlState.explicitInput !== undefined;
  let showInternals = initialUrlState.showInternals;

  let wasmModule: TenjiWasmModule | null = null;
  let engine: WasmTenjiEngine | null = null;
  let mecariModelPromise: Promise<void> | null = null;
  let whitespaceModelPromise: Promise<void> | null = null;
  let pronAlignerPromise: Promise<void> | null = null;
  let japaneseModelLoadController: AbortController | null = null;
  let pronAlignerRetryAfterMs = 0;
  let pronAlignerEpoch = 0;
  let requestSequence = 0;

  const abortJapaneseModelLoads = (): void => {
    if (japaneseModelLoadController !== null) {
      const controller = japaneseModelLoadController;
      japaneseModelLoadController = null;
      controller.abort();
    }
    mecariModelPromise = null;
    whitespaceModelPromise = null;
    pronAlignerPromise = null;
  };

  const getOrCreateJapaneseModelLoadSignal = (): AbortSignal => {
    if (
      japaneseModelLoadController === null ||
      japaneseModelLoadController.signal.aborted
    ) {
      japaneseModelLoadController = new AbortController();
    }
    return japaneseModelLoadController.signal;
  };

  let latestPrimaryText = '';
  let latestSpacedKanaText = '';
  let latestInternalsData: CachedInternalsData | null = null;
  let internalsDomDirty = false;
  const copyButtonResetters: Array<() => void> = [];

  const resetCopyButtons = (): void => {
    for (const reset of copyButtonResetters) {
      reset();
    }
  };

  const elementsByGroupId = new Map<number, HTMLElement[]>();
  let activeHighlightedElements: HTMLElement[] = [];

  const clearHighlights = (): void => {
    for (const el of activeHighlightedElements) {
      el.classList.remove('is-active');
    }
    activeHighlightedElements = [];
  };

  const activateGroups = (groupIds: readonly number[]): void => {
    clearHighlights();
    const seen = new Set<HTMLElement>();
    for (const gid of groupIds) {
      const list = elementsByGroupId.get(gid);
      if (!list) {
        continue;
      }
      for (const el of list) {
        if (!seen.has(el)) {
          seen.add(el);
          el.classList.add('is-active');
          activeHighlightedElements.push(el);
        }
      }
    }
  };

  const renderTrackSegments = (
    container: HTMLElement,
    segments: readonly TrackSegment[],
  ): void => {
    const doc = container.ownerDocument;
    const fragment = doc.createDocumentFragment();
    for (const seg of segments) {
      if (seg.text.length === 0) {
        continue;
      }
      const span = doc.createElement('span');
      span.className = 'tenji-seg';
      if (seg.isSpace) {
        span.classList.add('is-space');
        for (const ch of seg.text) {
          const cell = doc.createElement('span');
          if (ch === '\u2800') {
            cell.className = 'tenji-space-cell is-braille-space';
          } else if (ch === '\u3000') {
            cell.className = 'tenji-space-cell is-ideographic-space';
          } else {
            cell.className = 'tenji-space-cell is-ascii-space';
          }
          cell.textContent = ch;
          span.appendChild(cell);
        }
      } else {
        span.textContent = seg.text;
      }
      const gids = seg.groupIds;
      if (gids.length > 0) {
        span.dataset['alignGroup'] = gids.join(',');
      }
      for (const gid of gids) {
        let bucket = elementsByGroupId.get(gid);
        if (!bucket) {
          bucket = [];
          elementsByGroupId.set(gid, bucket);
        }
        bucket.push(span);
      }
      span.addEventListener('pointerenter', () => {
        activateGroups(gids);
      });
      span.addEventListener('pointerleave', () => {
        clearHighlights();
      });
      fragment.appendChild(span);
    }
    container.replaceChildren(fragment);
  };

  const progress: ProgressPresenter = {
    show(message: string, fraction: number | null): void {
      loadingStatusDot.classList.add('is-loading');
      loadingStatusText.textContent = message;
      progressBar.classList.add('is-active');
      if (fraction !== null) {
        progressBar.max = 1;
        progressBar.value = Math.max(0, Math.min(1, fraction));
      } else {
        progressBar.removeAttribute('value');
      }
    },
    setReady(modeSpec: ModeSpec): void {
      loadingStatusDot.classList.remove('is-loading');
      progressBar.classList.remove('is-active');
      loadingStatusText.textContent = `Ready · ${modeSpec.label}`;
      activeModeBadge.textContent = modeSpec.badge;
    },
  };

  const showError = (message: string): void => {
    errorBanner.textContent = message;
    errorBanner.classList.remove('tenji-hidden');
  };

  const clearError = (): void => {
    errorBanner.textContent = '';
    errorBanner.classList.add('tenji-hidden');
  };

  const updateModelsVersionBadge = (mode: DemoMode): void => {
    const visible = mode === 'ja_to_tenji' && modelsVersionLabel !== null;
    modelsVersionBadge.textContent = visible ? modelsVersionLabel : '';
    modelsVersionBadge.title = visible
      ? `Models version: ${modelsVersionLabel}`
      : '';
    modelsVersionBadge.classList.toggle('tenji-hidden', !visible);
  };

  const updateModeChrome = (mode: DemoMode): void => {
    const spec = getModeSpec(mode);
    const isJaMode = mode === 'ja_to_tenji';
    const isMcorpusMode = isJaMode && mcorpusCheckbox.checked;
    inputLabel.textContent = spec.inputLabel;
    inputTextArea.placeholder = isMcorpusMode
      ? mcorpusPlaceholder
      : spec.placeholder;
    constraintsBar.classList.toggle('tenji-hidden', !isJaMode);
    mcorpusHelperBar.classList.toggle('tenji-hidden', !isMcorpusMode);
    activeModeBadge.textContent = spec.badge;
    updateModelsVersionBadge(mode);
    sourceAlignLabel.textContent = spec.alignedSourceLabel;
    outputCardTitle.textContent =
      mode === 'tenji_to_kana' ? 'Hiragana Output' : 'Tenji Output';

    fineAlignAnchor.classList.toggle('tenji-invisible', !isJaMode);
    fineAlignAnchor.setAttribute('aria-hidden', isJaMode ? 'false' : 'true');
    fineAlignControl.classList.toggle('tenji-invisible', !isJaMode);
    fineAlignCheckbox.tabIndex = isJaMode ? 0 : -1;

    showKanaAnchor.classList.toggle('tenji-invisible', !isJaMode);
    showKanaAnchor.setAttribute('aria-hidden', isJaMode ? 'false' : 'true');
    showKanaControl.classList.toggle('tenji-invisible', !isJaMode);
    showKanaCheckbox.tabIndex = isJaMode ? 0 : -1;

    const isBrailleInput = mode === 'tenji_to_kana';
    inputTextArea.classList.toggle('is-braille', isBrailleInput);
    outputBody.classList.toggle('show-spaces', highlightSpacesCheckbox.checked);
    primaryOutput.classList.toggle('is-braille', !isBrailleInput);
    sourceAlignOutput.classList.toggle('is-braille', isBrailleInput);
  };

  const renderInternalsDomIfNeeded = (): void => {
    if (!showInternals || !internalsDomDirty || latestInternalsData === null) {
      return;
    }
    const data = latestInternalsData;
    internalsDomDirty = false;

    if (data.hasNormalizationChanges && data.normEditSpans.length > 0) {
      renderNormalizationAlignmentFromSpans(
        textEncoder.encode(data.sourceText),
        data.normEditSpans,
        textEncoder.encode(data.normalizedText),
        normalizationOutput,
      );
      normalizationSection.classList.remove('tenji-hidden');
    } else {
      normalizationOutput.replaceChildren();
      normalizationSection.classList.add('tenji-hidden');
    }

    const hasMcorpus = data.mcorpus.length > 0;
    const hasSentenceText = data.isMcorpus && data.sentenceText.length > 0;
    mcorpusOutput.textContent = hasMcorpus ? data.mcorpus : '';
    mcorpusRow.classList.toggle('tenji-hidden', !hasMcorpus);
    sentenceTextOutput.textContent = hasSentenceText ? data.sentenceText : '';
    sentenceTextRow.classList.toggle('tenji-hidden', !hasSentenceText);
    mcorpusOutputSection.classList.toggle(
      'tenji-hidden',
      !(hasMcorpus || hasSentenceText),
    );

    if (data.latticeJson.length > 0) {
      mecariLatticeEl.setAttribute('data-lattice', data.latticeJson);
      latticeSection.classList.remove('tenji-hidden');
    } else {
      mecariLatticeEl.removeAttribute('data-lattice');
      latticeSection.classList.add('tenji-hidden');
    }

    const insertedCount = data.whitespaceDecisions.filter(
      (d) => d.inserted,
    ).length;
    whitespaceSubtitle.textContent =
      data.whitespaceDecisions.length > 0
        ? `${insertedCount} of ${data.whitespaceDecisions.length} candidate boundaries received spaces`
        : 'MaxEnt boundary classifier decisions';
    renderWhitespaceDecisions(data.whitespaceDecisions, whitespaceOutput);
    whitespaceSection.classList.remove('tenji-hidden');
  };

  const applyInternalsVisibility = (): void => {
    if (
      inputState.activeMode !== 'ja_to_tenji' ||
      latestInternalsData === null
    ) {
      internalsBar.classList.add('tenji-hidden');
      internalsPanel.classList.add('tenji-hidden');
      return;
    }
    const data = latestInternalsData;
    const parts: string[] = [];
    if (data.hasNormalizationChanges) {
      parts.push(
        `${data.normChangeCount} normalization ${
          data.normChangeCount === 1 ? 'rewrite' : 'rewrites'
        }`,
      );
    }
    if (
      data.mcorpus.length > 0 ||
      (data.isMcorpus && data.sentenceText.length > 0)
    ) {
      parts.push('Annotated output');
    }
    if (data.latticeJson.length > 0) {
      parts.push('Lattice');
    }
    parts.push(
      `${data.whitespaceDecisions.length} whitespace ${
        data.whitespaceDecisions.length === 1 ? 'decision' : 'decisions'
      }`,
    );
    internalsSummary.textContent = parts.join(' · ');

    internalsBar.classList.remove('tenji-hidden');
    internalsToggleBtn.setAttribute(
      'aria-expanded',
      showInternals ? 'true' : 'false',
    );
    internalsCtaLabel.textContent = showInternals
      ? 'Hide internals'
      : 'Show internals';
    internalsPanel.classList.toggle('tenji-hidden', !showInternals);
    renderInternalsDomIfNeeded();
  };

  const clearOutputs = (): void => {
    clearHighlights();
    resetCopyButtons();
    elementsByGroupId.clear();
    latestPrimaryText = '';
    latestSpacedKanaText = '';
    latestInternalsData = null;
    internalsDomDirty = false;
    primaryOutput.replaceChildren();
    spacedKanaOutput.replaceChildren();
    sourceAlignOutput.replaceChildren();
    outputNote.textContent = '';
    outputNote.classList.add('tenji-hidden');
    outputSection.classList.add('tenji-hidden');
    internalsBar.classList.add('tenji-hidden');
    internalsPanel.classList.add('tenji-hidden');
    normalizationOutput.replaceChildren();
    normalizationSection.classList.add('tenji-hidden');
    mcorpusOutput.textContent = '';
    mcorpusRow.classList.add('tenji-hidden');
    sentenceTextOutput.textContent = '';
    sentenceTextRow.classList.add('tenji-hidden');
    mcorpusOutputSection.classList.add('tenji-hidden');
    mecariLatticeEl.removeAttribute('data-lattice');
    latticeSection.classList.add('tenji-hidden');
    whitespaceOutput.replaceChildren();
    whitespaceSection.classList.add('tenji-hidden');
  };

  const hasInFlightModelLoad = (): boolean =>
    mecariModelPromise !== null ||
    whitespaceModelPromise !== null ||
    pronAlignerPromise !== null;

  const createJapaneseModelProgress = (
    signal: AbortSignal,
  ): ProgressPresenter => ({
    show(message: string, fraction: number | null): void {
      if (!signal.aborted && inputState.activeMode === 'ja_to_tenji') {
        progress.show(message, fraction);
      }
    },
    setReady(modeSpec: ModeSpec): void {
      if (!signal.aborted && inputState.activeMode === 'ja_to_tenji') {
        progress.setReady(modeSpec);
      }
    },
  });

  const ensurePronAlignerLoaded = (
    mod: TenjiWasmModule,
    eng: WasmTenjiEngine,
    signal: AbortSignal,
  ): Promise<void> => {
    if (eng.hasPronAligner() || Date.now() < pronAlignerRetryAfterMs) {
      return Promise.resolve();
    }
    if (pronAlignerPromise !== null) {
      return pronAlignerPromise;
    }
    const attemptEpoch = pronAlignerEpoch;
    const scopedProgress = createJapaneseModelProgress(signal);
    let loadPromise: Promise<void> | null = null;
    loadPromise = (async () => {
      let buffer: WasmAlignedByteBuffer | null = null;
      let cacheDone: Promise<void> = Promise.resolve();
      let opened = false;
      try {
        const asset = await openAssetResponse(PRON_ALIGNER_FILENAME, {
          optional: true,
          signal,
        });
        opened = true;
        cacheDone = asset.cacheDone;
        buffer = await readResponseToAlignedBuffer(
          mod,
          asset.response,
          PRON_ALIGNER_FILENAME,
          scopedProgress,
          asset.fromCache,
          signal,
        );
        if (signal.aborted) {
          return;
        }
        await cacheDone;
        if (signal.aborted) {
          return;
        }
        checkWasmStatus(
          eng.loadPronAlignerFromBuffer(buffer),
          `Loading ${PRON_ALIGNER_FILENAME}`,
        );
      } catch (err: unknown) {
        if (signal.aborted || isAbortError(err)) {
          return;
        }
        if (opened) {
          await cacheDone.catch(() => {});
          await deleteCachedAsset(PRON_ALIGNER_FILENAME);
        }
        // PronAligner is optional (`JapaneseToTenjiConverter` falls back to
        // subnode alignment when unavailable). Suppress per-keystroke retries:
        // latch until `online` on permanent 4xx, or back off on transient errors.
        if (attemptEpoch === pronAlignerEpoch) {
          const isPermanentMissing =
            err instanceof HttpStatusError &&
            err.status >= 400 &&
            err.status < 500 &&
            err.status !== 408 &&
            err.status !== 429;
          pronAlignerRetryAfterMs = isPermanentMissing
            ? Number.POSITIVE_INFINITY
            : Date.now() + NETWORK_BACKOFF_MS;
        }
      } finally {
        if (buffer !== null) {
          buffer.delete();
        }
        if (pronAlignerPromise === loadPromise) {
          pronAlignerPromise = null;
        }
      }
    })();
    pronAlignerPromise = loadPromise;
    return loadPromise;
  };

  const ensureWhitespaceModelLoaded = (
    mod: TenjiWasmModule,
    eng: WasmTenjiEngine,
    signal: AbortSignal,
  ): Promise<void> => {
    if (eng.hasWhitespaceModel()) {
      return Promise.resolve();
    }
    if (whitespaceModelPromise !== null) {
      return whitespaceModelPromise;
    }
    const scopedProgress = createJapaneseModelProgress(signal);
    scopedProgress.show(`Loading ${WHITESPACE_MODEL_FILENAME}…`, null);
    let loadPromise: Promise<void> | null = null;
    loadPromise = (async () => {
      let buffer: WasmAlignedByteBuffer | null = null;
      let cacheDone: Promise<void> = Promise.resolve();
      let opened = false;
      try {
        const asset = await openAssetResponse(WHITESPACE_MODEL_FILENAME, {
          signal,
        });
        opened = true;
        cacheDone = asset.cacheDone;
        buffer = await readResponseToAlignedBuffer(
          mod,
          asset.response,
          WHITESPACE_MODEL_FILENAME,
          scopedProgress,
          asset.fromCache,
          signal,
        );
        if (signal.aborted) {
          throw createAbortError();
        }
        await cacheDone;
        if (signal.aborted) {
          throw createAbortError();
        }
        checkWasmStatus(
          eng.loadWhitespaceModelFromBuffer(buffer),
          `Loading ${WHITESPACE_MODEL_FILENAME}`,
        );
      } catch (err: unknown) {
        if (opened && !signal.aborted && !isAbortError(err)) {
          await cacheDone.catch(() => {});
          await deleteCachedAsset(WHITESPACE_MODEL_FILENAME);
        }
        throw err;
      } finally {
        if (buffer !== null) {
          buffer.delete();
        }
        if (whitespaceModelPromise === loadPromise) {
          whitespaceModelPromise = null;
        }
      }
    })();
    whitespaceModelPromise = loadPromise;
    return loadPromise;
  };

  const ensureMecariModelLoaded = (
    mod: TenjiWasmModule,
    eng: WasmTenjiEngine,
    signal: AbortSignal,
  ): Promise<void> => {
    if (eng.hasMecariModel()) {
      return Promise.resolve();
    }
    if (mecariModelPromise !== null) {
      return mecariModelPromise;
    }
    const scopedProgress = createJapaneseModelProgress(signal);
    scopedProgress.show(`Loading ${MECARI_TENJI_FILENAME}…`, null);
    let loadPromise: Promise<void> | null = null;
    loadPromise = (async () => {
      let buffer: WasmAlignedByteBuffer | null = null;
      let cacheDone: Promise<void> = Promise.resolve();
      let opened = false;
      try {
        const asset = await openAssetResponse(MECARI_TENJI_FILENAME, {signal});
        opened = true;
        cacheDone = asset.cacheDone;
        if (signal.aborted) {
          await asset.response.body?.cancel().catch(() => {});
          throw createAbortError();
        }
        buffer = await readResponseToAlignedBuffer(
          mod,
          asset.response,
          MECARI_TENJI_FILENAME,
          scopedProgress,
          asset.fromCache,
          signal,
        );
        if (signal.aborted) {
          throw createAbortError();
        }
        await cacheDone;
        if (signal.aborted) {
          throw createAbortError();
        }
        scopedProgress.show(`Initializing ${MECARI_TENJI_FILENAME}…`, 1);
        await new Promise<void>((resolve) => {
          let settled = false;
          let rafId = 0;
          const finish = (): void => {
            if (!settled) {
              settled = true;
              resolve();
            }
          };
          const timer = window.setTimeout(() => {
            window.cancelAnimationFrame(rafId);
            finish();
          }, 50);
          rafId = window.requestAnimationFrame(() => {
            window.clearTimeout(timer);
            finish();
          });
        });
        if (signal.aborted) {
          throw createAbortError();
        }
        checkWasmStatus(
          eng.loadMecariModelFromBuffer(buffer),
          `Initializing ${MECARI_TENJI_FILENAME}`,
        );
      } catch (err: unknown) {
        if (opened && !signal.aborted && !isAbortError(err)) {
          await cacheDone.catch(() => {});
          await deleteCachedAsset(MECARI_TENJI_FILENAME);
        }
        throw err;
      } finally {
        if (mecariModelPromise === loadPromise) {
          mecariModelPromise = null;
        }
        if (buffer !== null) {
          buffer.delete();
        }
      }
    })();
    mecariModelPromise = loadPromise;
    return loadPromise;
  };

  type AssetProbeStatus = 'available' | 'missing' | 'unknown' | 'offline';

  interface JapaneseModelProbeResult {
    readonly status: AssetProbeStatus;
    readonly offlineMode: boolean;
  }

  let jaPillDisabledForOffline = false;

  const probeJapaneseModelsAvailable =
    async (): Promise<JapaneseModelProbeResult> => {
      const cache = await openModelCache();
      let anyNetworkReachable = false;
      let anyHardNetworkFailure = false;
      let anyTimeoutOrServerError = false;
      const checkAsset = async (
        filename: string,
        isLoadedInEngine: boolean,
      ): Promise<AssetProbeStatus> => {
        if (isLoadedInEngine) {
          return 'available';
        }
        const url = resolveModelAssetUrl(filename);
        let isCached = false;
        if (cache !== null) {
          try {
            isCached = Boolean(await cache.match(url));
          } catch {
            // Ignore CacheStorage lookup errors.
          }
        }
        if (isOfflineForUrl(url)) {
          return isCached ? 'available' : 'offline';
        }
        try {
          const resp = await probeHeadResponse(url, true);
          if (resp.ok || resp.status === 405 || resp.status === 501) {
            anyNetworkReachable = true;
            return 'available';
          }
          if (
            resp.status >= 400 &&
            resp.status < 500 &&
            resp.status !== 408 &&
            resp.status !== 429
          ) {
            anyNetworkReachable = true;
            return 'missing';
          }
          anyTimeoutOrServerError = true;
          return isCached ? 'available' : 'unknown';
        } catch (err: unknown) {
          if (isAbortError(err)) {
            anyTimeoutOrServerError = true;
            return isCached ? 'available' : 'unknown';
          }
          anyHardNetworkFailure = true;
          return isCached ? 'available' : 'offline';
        }
      };
      const [mecariStatus, wsStatus] = await Promise.all([
        checkAsset(
          MECARI_TENJI_FILENAME,
          Boolean(engine && engine.hasMecariModel()),
        ),
        checkAsset(
          WHITESPACE_MODEL_FILENAME,
          Boolean(engine && engine.hasWhitespaceModel()),
        ),
      ]);
      const explicitOffline = isOfflineForUrl(
        resolveModelAssetUrl(MECARI_TENJI_FILENAME),
      );
      const offlineMode =
        explicitOffline ||
        (anyHardNetworkFailure &&
          !anyNetworkReachable &&
          !anyTimeoutOrServerError);

      let status: AssetProbeStatus;
      if (mecariStatus === 'available' && wsStatus === 'available') {
        status = 'available';
      } else if (offlineMode) {
        status = 'offline';
      } else if (mecariStatus === 'missing' || wsStatus === 'missing') {
        status = 'missing';
      } else {
        status = 'unknown';
      }
      return {status, offlineMode};
    };

  const applyJapaneseModeAvailability = (
    probeResult: JapaneseModelProbeResult,
  ): void => {
    const jaRadio = form.querySelector<HTMLInputElement>(
      'input[type="radio"][name="mode"][value="ja_to_tenji"]',
    );
    if (!jaRadio) {
      return;
    }
    const isLoaded = Boolean(engine && engine.isJapaneseToTenjiReady());
    const isOfflineUnavailable = !isLoaded && probeResult.status === 'offline';
    const isMissing = !isLoaded && probeResult.status === 'missing';
    const shouldDisable =
      isOfflineUnavailable ||
      (isMissing && inputState.activeMode !== 'ja_to_tenji');
    jaRadio.disabled = shouldDisable;
    jaPillDisabledForOffline = isOfflineUnavailable;
    const pillLabel = jaRadio.closest('label');
    if (pillLabel) {
      if (isOfflineUnavailable) {
        pillLabel.title = 'Models not cached for offline use';
      } else if (shouldDisable) {
        pillLabel.title = 'Unavailable in local ./models/ directory';
      } else {
        pillLabel.title = '';
      }
    }
  };

  const runConversion = async (): Promise<void> => {
    if (wasmModule === null || engine === null) {
      return;
    }
    const seq = ++requestSequence;
    const activeMode = inputState.activeMode;
    const modeSpec = getModeSpec(activeMode);
    const rawInput = inputTextArea.value;
    inputState.setCurrentInput(rawInput);

    clearError();
    updateModeChrome(activeMode);
    syncUrlFromState(
      activeMode,
      rawInput,
      mcorpusCheckbox.checked,
      fineAlignCheckbox.checked,
      showKanaCheckbox.checked,
      highlightSpacesCheckbox.checked,
      showInternals,
    );

    if (rawInput.length === 0) {
      if (activeMode !== 'ja_to_tenji') {
        abortJapaneseModelLoads();
      }
      if (
        activeMode !== 'ja_to_tenji' ||
        engine.isJapaneseToTenjiReady() ||
        !hasInFlightModelLoad()
      ) {
        progress.setReady(modeSpec);
      }
      clearOutputs();
      return;
    }

    // Rule-based modes (`Kana -> Tenji` and `Tenji -> Hiragana`) execute
    // immediately without waiting for or downloading any external model files!
    if (activeMode === 'kana_to_tenji' || activeMode === 'tenji_to_kana') {
      abortJapaneseModelLoads();
      progress.setReady(modeSpec);
      const statusOrRes =
        activeMode === 'kana_to_tenji'
          ? wasmModule.TenjiWebDemoEngine.convertKanaToTenji(rawInput)
          : wasmModule.TenjiWebDemoEngine.convertTenjiToHiragana(rawInput);
      try {
        if (!statusOrRes.ok) {
          const status = statusOrRes.status;
          try {
            showError(`Conversion failed: ${status.message}`);
          } finally {
            status.delete();
          }
          clearOutputs();
          return;
        }
        const convRes = statusOrRes.value;
        try {
          const outputText = convRes.output;
          const supportedPrefixBytes = convRes.supportedPrefixBytes;
          const edits = convRes.edits;
          let spans: readonly EditSpan[] = [];
          try {
            spans = extractEditSpans(edits, showError).spans;
          } finally {
            edits.delete();
          }

          clearHighlights();
          resetCopyButtons();
          elementsByGroupId.clear();
          latestPrimaryText = outputText;
          latestSpacedKanaText = '';
          latestInternalsData = null;
          internalsDomDirty = false;

          const twoWay = buildTwoWayAlignment(rawInput, outputText, spans);
          renderTrackSegments(primaryOutput, twoWay.targetSegments);
          renderTrackSegments(sourceAlignOutput, twoWay.sourceSegments);
          spacedKanaOutput.replaceChildren();
          spacedKanaRow.classList.add('tenji-hidden');

          const inputUtf8Len = textEncoder.encode(rawInput).byteLength;
          if (
            activeMode === 'kana_to_tenji' &&
            supportedPrefixBytes < inputUtf8Len
          ) {
            outputNote.textContent =
              'Unsupported characters (such as kanji) were omitted. Switch to Japanese → Tenji mode to convert kanji.';
            outputNote.classList.remove('tenji-hidden');
          } else {
            outputNote.textContent = '';
            outputNote.classList.add('tenji-hidden');
          }

          outputSection.classList.remove('tenji-hidden');
          applyInternalsVisibility();
        } finally {
          convRes.delete();
        }
      } finally {
        statusOrRes.delete();
      }
      return;
    }

    // `Japanese -> Tenji` mode: stream & cache required models on demand.
    const needsPronAligner =
      fineAlignCheckbox.checked &&
      !engine.hasPronAligner() &&
      Date.now() >= pronAlignerRetryAfterMs;
    const needsModels =
      needsPronAligner ||
      !engine.hasWhitespaceModel() ||
      !engine.hasMecariModel();
    if (needsModels && !hasInFlightModelLoad()) {
      progress.show(`Loading ${modeSpec.label} models…`, null);
    }
    const loadSignal = getOrCreateJapaneseModelLoadSignal();
    try {
      if (fineAlignCheckbox.checked) {
        await ensurePronAlignerLoaded(wasmModule, engine, loadSignal);
        if (seq !== requestSequence || loadSignal.aborted) {
          return;
        }
      }
      await ensureWhitespaceModelLoaded(wasmModule, engine, loadSignal);
      if (seq !== requestSequence || loadSignal.aborted) {
        return;
      }
      await ensureMecariModelLoaded(wasmModule, engine, loadSignal);
      if (seq !== requestSequence || loadSignal.aborted) {
        return;
      }
      if (
        japaneseModelLoadController?.signal === loadSignal &&
        !hasInFlightModelLoad()
      ) {
        japaneseModelLoadController = null;
      }
      progress.setReady(modeSpec);

      const isMcorpus = mcorpusCheckbox.checked;
      const statusOrRes = engine.convertJapaneseToTenji(
        rawInput,
        fineAlignCheckbox.checked,
        isMcorpus,
      );
      try {
        if (!statusOrRes.ok) {
          const status = statusOrRes.status;
          try {
            showError(`Conversion failed: ${status.message}`);
          } finally {
            status.delete();
          }
          clearOutputs();
          return;
        }

        const res = statusOrRes.value;
        try {
          const sourceText = res.sourceText;
          const normalizedText = res.normalizedText;
          const hasNormalizationChanges = Boolean(res.hasNormalizationChanges);
          const spacedKana = res.spacedKana;
          const tenji = res.tenji;
          const sentenceText = res.sentenceText;
          const mcorpus = res.mcorpus;
          const latticeJson = res.latticeJson;
          const whitespaceDiagnostics = res.whitespaceDiagnostics;

          if (sourceText.length === 0 && tenji.length === 0) {
            clearOutputs();
            return;
          }

          let normEditSpans: readonly EditSpan[] = [];
          let normChangeCount = 0;
          if (hasNormalizationChanges) {
            const normEdits = res.normalizationEdits;
            try {
              const extracted = extractEditSpans(normEdits, showError);
              normEditSpans = extracted.spans;
              normChangeCount = extracted.changeCount;
            } finally {
              normEdits.delete();
            }
          }

          let jaToKanaSpans: readonly EditSpan[] = [];
          const jaToKanaEdits = res.jaToKanaEdits;
          try {
            jaToKanaSpans = extractEditSpans(jaToKanaEdits, showError).spans;
          } finally {
            jaToKanaEdits.delete();
          }

          let kanaToTenjiSpans: readonly EditSpan[] = [];
          const kanaToTenjiEdits = res.kanaToTenjiEdits;
          try {
            kanaToTenjiSpans = extractEditSpans(
              kanaToTenjiEdits,
              showError,
            ).spans;
          } finally {
            kanaToTenjiEdits.delete();
          }

          clearHighlights();
          resetCopyButtons();
          elementsByGroupId.clear();
          latestPrimaryText = tenji;
          latestSpacedKanaText = spacedKana;

          const threeWay = buildThreeWayAlignment(
            sourceText,
            spacedKana,
            tenji,
            jaToKanaSpans,
            kanaToTenjiSpans,
          );
          renderTrackSegments(primaryOutput, threeWay.tenjiSegments);
          renderTrackSegments(spacedKanaOutput, threeWay.kanaSegments);
          renderTrackSegments(sourceAlignOutput, threeWay.sourceSegments);

          spacedKanaRow.classList.toggle(
            'tenji-hidden',
            !showKanaCheckbox.checked,
          );
          outputNote.textContent = '';
          outputNote.classList.add('tenji-hidden');
          outputSection.classList.remove('tenji-hidden');

          latestInternalsData = {
            isMcorpus,
            sourceText,
            normalizedText,
            hasNormalizationChanges,
            normEditSpans,
            normChangeCount,
            sentenceText,
            mcorpus,
            latticeJson,
            whitespaceDecisions: parseWhitespaceDiagnostics(
              whitespaceDiagnostics,
            ),
          };
          internalsDomDirty = true;
          applyInternalsVisibility();
        } finally {
          res.delete();
        }
      } finally {
        statusOrRes.delete();
      }
    } catch (err: unknown) {
      if (seq === requestSequence && !isAbortError(err)) {
        clearOutputs();
        progress.setReady(modeSpec);
        showError(err instanceof Error ? err.message : String(err));
      }
    } finally {
      if (
        seq !== requestSequence &&
        !hasInFlightModelLoad() &&
        (inputTextArea.value.length === 0 ||
          inputState.activeMode !== 'ja_to_tenji')
      ) {
        progress.setReady(getModeSpec(inputState.activeMode));
      }
    }
  };

  updateModeChrome(inputState.activeMode);

  clearInputBtn.addEventListener('click', () => {
    inputState.setCurrentInput('');
    inputTextArea.value = '';
    void runConversion();
    inputTextArea.focus();
  });

  mcorpusHelperBar.addEventListener('click', (event: MouseEvent) => {
    const target = event.target;
    if (!(target instanceof Element)) {
      return;
    }
    const chip = target.closest<HTMLButtonElement>('[data-mcorpus-example]');
    const example = chip?.dataset['mcorpusExample'];
    if (example === undefined) {
      return;
    }
    mcorpusCheckbox.checked = true;
    inputState.setCurrentInput(example);
    inputTextArea.value = example;
    updateModeChrome(inputState.activeMode);
    void runConversion();
    inputTextArea.focus();
  });

  inputTextArea.addEventListener('input', () => {
    inputState.setCurrentInput(inputTextArea.value);
    void runConversion();
  });

  form.addEventListener('change', (event: Event) => {
    if (
      event.target instanceof HTMLInputElement &&
      event.target.name === 'mode'
    ) {
      const nextMode = getSelectedMode(form);
      hasExplicitModeSelection = true;
      if (nextMode !== inputState.activeMode) {
        inputTextArea.value = inputState.switchMode(
          nextMode,
          inputTextArea.value,
        );
        updateModeChrome(inputState.activeMode);
      }
      void runConversion();
      return;
    }
    if (event.target === mcorpusCheckbox) {
      updateModeChrome(inputState.activeMode);
      void runConversion();
      return;
    }
    if (
      event.target === inputTextArea &&
      inputTextArea.value !== inputState.currentInput
    ) {
      inputState.setCurrentInput(inputTextArea.value);
      void runConversion();
    }
  });

  form.addEventListener('submit', (event: Event) => {
    event.preventDefault();
    void runConversion();
  });

  window.addEventListener('popstate', () => {
    inputState.setCurrentInput(inputTextArea.value);
    const popped = populateStateFromUrl(
      form,
      mcorpusCheckbox,
      fineAlignCheckbox,
      showKanaCheckbox,
      highlightSpacesCheckbox,
    );
    inputTextArea.value = inputState.applyUrlNavigation(
      popped.mode,
      popped.explicitInput,
    );
    hasExplicitModeSelection = popped.hasExplicitModeParam;
    hasExplicitInputSelection = popped.explicitInput !== undefined;
    showInternals = popped.showInternals;
    updateModeChrome(inputState.activeMode);
    void runConversion();
  });

  try {
    progress.show('Loading Tenji WebAssembly runtime…', null);
    const offlineAtStartup = isOfflineForUrl(
      resolveModelAssetUrl(MECARI_TENJI_FILENAME),
    );
    const [loadedWasm, startupOfflineProbe] = await Promise.all([
      loadTenjiWasm(),
      offlineAtStartup ? probeJapaneseModelsAvailable() : Promise.resolve(null),
    ]);
    wasmModule = loadedWasm;
    engine = new wasmModule.TenjiWebDemoEngine();

    const fallbackToKanaIfJapaneseUnavailable = (
      probeResult: JapaneseModelProbeResult,
    ): boolean => {
      const isUnavailable =
        probeResult.status === 'missing' || probeResult.status === 'offline';
      if (
        isUnavailable &&
        !hasExplicitModeSelection &&
        inputState.activeMode === 'ja_to_tenji'
      ) {
        inputState.setCurrentInput(inputTextArea.value);
        const transferCurrentInput =
          hasExplicitInputSelection ||
          inputState.currentInput !== getModeSpec('ja_to_tenji').defaultSample;
        inputTextArea.value = inputState.fallbackInitialMode('kana_to_tenji', {
          transferCurrentInput,
        });
        setSelectedMode(form, inputState.activeMode);
        updateModeChrome(inputState.activeMode);
        return true;
      }
      return false;
    };

    if (startupOfflineProbe !== null) {
      fallbackToKanaIfJapaneseUnavailable(startupOfflineProbe);
      applyJapaneseModeAvailability(startupOfflineProbe);
    }

    let probeSequence = 0;
    const refreshModelAvailability = (retryIfUnloaded: boolean): void => {
      const probeSeq = ++probeSequence;
      recentHeadResponses.clear();
      modelNetworkFallbackUntilMs = 0;
      void probeJapaneseModelsAvailable().then((result) => {
        if (probeSeq !== probeSequence) {
          return;
        }
        applyJapaneseModeAvailability(result);
        if (
          retryIfUnloaded &&
          !result.offlineMode &&
          result.status !== 'missing' &&
          result.status !== 'offline' &&
          inputState.activeMode === 'ja_to_tenji' &&
          engine !== null &&
          !engine.isJapaneseToTenjiReady() &&
          inputTextArea.value.length > 0
        ) {
          void runConversion();
        }
      });
    };
    onLiveAssetNetworkSuccess = (): void => {
      if (jaPillDisabledForOffline) {
        refreshModelAvailability(false);
      }
    };
    window.addEventListener('online', () => {
      pronAlignerEpoch++;
      pronAlignerRetryAfterMs = 0;
      refreshModelAvailability(true);
      if (modelsVersionLabel === null || !engine?.isJapaneseToTenjiReady()) {
        void fetchModelsVersionLabel().then((version) => {
          if (version !== null) {
            modelsVersionLabel = version;
            updateModelsVersionBadge(inputState.activeMode);
          }
        });
      }
    });
    window.addEventListener('offline', () => {
      refreshModelAvailability(false);
    });

    const attachCopyButton = (
      button: HTMLButtonElement,
      defaultLabel: string,
      getText: () => string,
      errorContext: string,
    ): void => {
      let timer: number | null = null;
      copyButtonResetters.push(() => {
        if (timer !== null) {
          window.clearTimeout(timer);
          timer = null;
        }
        button.textContent = defaultLabel;
        button.classList.remove('is-copied');
      });
      button.addEventListener('click', () => {
        void (async () => {
          try {
            await copyTextToClipboard(getText());
            if (timer !== null) {
              window.clearTimeout(timer);
            }
            button.textContent = 'Copied!';
            button.classList.add('is-copied');
            timer = window.setTimeout(() => {
              button.textContent = defaultLabel;
              button.classList.remove('is-copied');
              timer = null;
            }, 1500);
          } catch (err: unknown) {
            showError(
              `Failed to copy ${errorContext}: ${
                err instanceof Error ? err.message : String(err)
              }`,
            );
          }
        })();
      });
    };

    attachCopyButton(copyOutputBtn, 'Copy', () => latestPrimaryText, 'output');
    attachCopyButton(
      copyKanaBtn,
      'Copy kana',
      () => latestSpacedKanaText,
      'kana',
    );
    attachCopyButton(
      copyMcorpusBtn,
      'Copy',
      () => mcorpusOutput.textContent ?? '',
      'mcorpus output',
    );
    attachCopyButton(
      copySentenceTextBtn,
      'Copy',
      () => sentenceTextOutput.textContent ?? '',
      'sentence text',
    );

    internalsToggleBtn.addEventListener('click', () => {
      showInternals = !showInternals;
      applyInternalsVisibility();
      syncUrlFromState(
        inputState.activeMode,
        inputTextArea.value,
        mcorpusCheckbox.checked,
        fineAlignCheckbox.checked,
        showKanaCheckbox.checked,
        highlightSpacesCheckbox.checked,
        showInternals,
      );
    });

    outputToolbar.addEventListener('change', (event: Event) => {
      if (event.target === showKanaCheckbox) {
        spacedKanaRow.classList.toggle(
          'tenji-hidden',
          inputState.activeMode !== 'ja_to_tenji' || !showKanaCheckbox.checked,
        );
        syncUrlFromState(
          inputState.activeMode,
          inputTextArea.value,
          mcorpusCheckbox.checked,
          fineAlignCheckbox.checked,
          showKanaCheckbox.checked,
          highlightSpacesCheckbox.checked,
          showInternals,
        );
        return;
      }
      if (event.target === highlightSpacesCheckbox) {
        outputBody.classList.toggle(
          'show-spaces',
          highlightSpacesCheckbox.checked,
        );
        syncUrlFromState(
          inputState.activeMode,
          inputTextArea.value,
          mcorpusCheckbox.checked,
          fineAlignCheckbox.checked,
          showKanaCheckbox.checked,
          highlightSpacesCheckbox.checked,
          showInternals,
        );
        return;
      }
      void runConversion();
    });

    await runConversion();

    // Defer non-critical background fetches (service worker precache, version
    // badge, and model availability probing) until after initial conversion
    // completes so they do not contend with startup on high-latency hosts.
    if (startupOfflineProbe === null) {
      const initialJaLoadFailed =
        inputState.activeMode === 'ja_to_tenji' &&
        !hasInFlightModelLoad() &&
        inputTextArea.value.length > 0 &&
        !engine.isJapaneseToTenjiReady();
      if (initialJaLoadFailed && !hasExplicitModeSelection) {
        const probeSeq = ++probeSequence;
        const fallbackProbe = await probeJapaneseModelsAvailable();
        if (probeSeq === probeSequence) {
          const switched = fallbackToKanaIfJapaneseUnavailable(fallbackProbe);
          applyJapaneseModeAvailability(fallbackProbe);
          if (switched) {
            await runConversion();
          }
        }
      } else {
        const probeSeq = ++probeSequence;
        void probeJapaneseModelsAvailable().then((result) => {
          if (probeSeq !== probeSequence) {
            return;
          }
          applyJapaneseModeAvailability(result);
        });
      }
    }
    void fetchModelsVersionLabel().then((version) => {
      if (version !== null) {
        modelsVersionLabel = version;
        updateModelsVersionBadge(inputState.activeMode);
      }
    });
    registerServiceWorker();
  } catch (err: unknown) {
    loadingStatusDot.classList.remove('is-loading');
    progressBar.classList.remove('is-active');
    loadingStatusText.textContent = '';
    showError(
      `Failed to initialize Tenji WebAssembly demo: ${
        err instanceof Error ? err.message : String(err)
      }`,
    );
  }
});
