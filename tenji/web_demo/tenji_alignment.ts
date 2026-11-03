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
 * Pure TypeScript alignment, UTF-8/UTF-16 offset mapping, and diagnostic
 * parsing utilities for the Tenji WebAssembly demo.
 */

/** Minimal structural interface matching Embind `Status`. */
export declare interface EditsStepStatus {
  readonly message: string;
  delete(): void;
}

/** Minimal structural interface matching Embind `StatusOr<bool>`. */
export declare interface EditsStepResult {
  readonly ok: boolean;
  readonly status: EditsStepStatus;
  readonly value: boolean;
  delete(): void;
}

/** Minimal structural interface matching Embind `icu::Edits::Iterator`. */
export declare interface EditsIteratorLike {
  next(): EditsStepResult;
  hasChange(): boolean;
  sourceIndex(): number;
  oldLength(): number;
  destinationIndex(): number;
  newLength(): number;
  delete(): void;
}

/** Minimal structural interface matching Embind `icu::Edits`. */
export declare interface EditsLike {
  getFineIterator(): EditsIteratorLike;
}

/** UTF-8 byte edit span produced by `icu::Edits::getFineIterator()`. */
export interface EditSpan {
  readonly hasChange: boolean;
  readonly sourceIndex: number;
  readonly oldLength: number;
  readonly destinationIndex: number;
  readonly newLength: number;
}

/** Extracted edit spans plus count of changed spans. */
export interface ExtractedEdits {
  readonly spans: readonly EditSpan[];
  readonly changeCount: number;
}

/** Atomic 2-way aligned byte/character pair between `source` and `target`. */
export interface AlignedPair {
  readonly id: number;
  readonly hasChange: boolean;
  readonly sourceText: string;
  readonly targetText: string;
  readonly srcUtf8Begin: number;
  readonly srcUtf8End: number;
  readonly dstUtf8Begin: number;
  readonly dstUtf8End: number;
}

/** Renderable token segment in one of the synchronized text tracks. */
export interface TrackSegment {
  readonly text: string;
  readonly groupIds: readonly number[];
  readonly isChanged: boolean;
  readonly isInsertedOrDeleted: boolean;
  readonly isSpace: boolean;
}

/** Synchronized 3-way alignment across Japanese, Spaced Kana, and Tenji. */
export interface ThreeWayAlignment {
  readonly sourceSegments: readonly TrackSegment[];
  readonly kanaSegments: readonly TrackSegment[];
  readonly tenjiSegments: readonly TrackSegment[];
}

/** Synchronized 2-way alignment between a source string and output string. */
export interface TwoWayAlignment {
  readonly sourceSegments: readonly TrackSegment[];
  readonly targetSegments: readonly TrackSegment[];
}

/** Single weighted feature contributing to a MaxEnt class score. */
export interface WhitespaceFeatureWeight {
  readonly name: string;
  readonly weight: string;
}

/** Per-class MaxEnt score breakdown for a whitespace insertion candidate. */
export interface WhitespaceClassScore {
  readonly className: string;
  readonly totalScore: string;
  readonly bias: string;
  readonly features: readonly WhitespaceFeatureWeight[];
}

/** Parsed whitespace insertion decision before a surface/pronunciation span. */
export interface WhitespaceDecision {
  readonly inserted: boolean;
  readonly target: string;
  readonly classes: readonly WhitespaceClassScore[];
  readonly note: string;
}

const textEncoder = new TextEncoder();

/** Braille blank cell U+2800 (`⠀`). */
export const BRAILLE_SPACE = '\u2800';

/** Returns true if `text` consists solely of space characters (` `, `　`, `⠀`). */
export function isSpaceOnlySegment(text: string): boolean {
  if (text.length === 0) {
    return false;
  }
  for (let i = 0; i < text.length; i++) {
    const ch = text[i];
    if (ch !== ' ' && ch !== '\u3000' && ch !== BRAILLE_SPACE) {
      return false;
    }
  }
  return true;
}

/**
 * Extracts `EditSpan[]` from an Embind `icu::Edits` handle and deletes
 * intermediate Embind iterator/step handles deterministically.
 */
export function extractEditSpans(
  edits: EditsLike,
  onError?: (message: string) => void,
): ExtractedEdits {
  const iterator = edits.getFineIterator();
  const spans: EditSpan[] = [];
  let changeCount = 0;
  try {
    while (true) {
      const step = iterator.next();
      try {
        if (!step.ok) {
          const status = step.status;
          try {
            if (onError) {
              onError(`Failed to iterate icu::Edits: ${status.message}`);
            }
          } finally {
            status.delete();
          }
          return {spans: [], changeCount: 0};
        }
        if (!step.value) {
          break;
        }
        const hasChange = Boolean(iterator.hasChange());
        if (hasChange) {
          changeCount++;
        }
        spans.push({
          hasChange,
          sourceIndex: iterator.sourceIndex(),
          oldLength: iterator.oldLength(),
          destinationIndex: iterator.destinationIndex(),
          newLength: iterator.newLength(),
        });
      } finally {
        step.delete();
      }
    }
  } finally {
    iterator.delete();
  }
  return {spans, changeCount};
}

/**
 * Builds a lookup table from UTF-8 byte boundary offsets `[0..utf8ByteLen]` to
 * JS string UTF-16 code-unit indices `[0..text.length]`.
 */
export function buildUtf8ToUtf16Map(text: string): {
  readonly utf8ByteLength: number;
  readonly utf8ToUtf16: Uint32Array;
} {
  const utf8 = textEncoder.encode(text);
  const map = new Uint32Array(utf8.length + 1);
  let bytePos = 0;
  let u16Pos = 0;
  while (u16Pos < text.length) {
    const cp = text.codePointAt(u16Pos) ?? 0;
    const u16Step = cp > 0xffff ? 2 : 1;
    let utf8Step = 1;
    if (cp > 0xffff) {
      utf8Step = 4;
    } else if (cp > 0x7ff) {
      utf8Step = 3;
    } else if (cp > 0x7f) {
      utf8Step = 2;
    }
    for (let b = 0; b < utf8Step && bytePos + b <= utf8.length; b++) {
      map[bytePos + b] = u16Pos;
    }
    bytePos += utf8Step;
    u16Pos += u16Step;
  }
  map[utf8.length] = text.length;
  return {utf8ByteLength: utf8.length, utf8ToUtf16: map};
}

function sliceByUtf8Range(
  text: string,
  utf8ToUtf16: Uint32Array,
  beginByte: number,
  endByte: number,
): string {
  const clampedBegin = Math.max(0, Math.min(beginByte, utf8ToUtf16.length - 1));
  const clampedEnd = Math.max(
    clampedBegin,
    Math.min(endByte, utf8ToUtf16.length - 1),
  );
  return text.slice(utf8ToUtf16[clampedBegin], utf8ToUtf16[clampedEnd]);
}

function utf8CodePointByteLength(cp: number): number {
  if (cp > 0xffff) {
    return 4;
  }
  if (cp > 0x7ff) {
    return 3;
  }
  if (cp > 0x7f) {
    return 2;
  }
  return 1;
}

/**
 * Expands `EditSpan[]` into atomic `AlignedPair[]`, splitting unchanged spans
 * into individual Unicode code points so character-by-character hover works
 * even across unchanged runs (e.g. digits `23`, kana `の`, or ASCII words).
 */
export function buildAlignedPairs(
  sourceText: string,
  targetText: string,
  spans: readonly EditSpan[],
): AlignedPair[] {
  const srcMap = buildUtf8ToUtf16Map(sourceText);
  const dstMap = buildUtf8ToUtf16Map(targetText);
  const pairs: AlignedPair[] = [];
  let nextId = 0;

  for (const span of spans) {
    if (span.hasChange || span.oldLength !== span.newLength) {
      const srcBegin = span.sourceIndex;
      const srcEnd = span.sourceIndex + span.oldLength;
      const dstBegin = span.destinationIndex;
      const dstEnd = span.destinationIndex + span.newLength;
      pairs.push({
        id: nextId++,
        hasChange: true,
        sourceText: sliceByUtf8Range(
          sourceText,
          srcMap.utf8ToUtf16,
          srcBegin,
          srcEnd,
        ),
        targetText: sliceByUtf8Range(
          targetText,
          dstMap.utf8ToUtf16,
          dstBegin,
          dstEnd,
        ),
        srcUtf8Begin: srcBegin,
        srcUtf8End: srcEnd,
        dstUtf8Begin: dstBegin,
        dstUtf8End: dstEnd,
      });
      continue;
    }

    const slice = sliceByUtf8Range(
      sourceText,
      srcMap.utf8ToUtf16,
      span.sourceIndex,
      span.sourceIndex + span.oldLength,
    );
    let relByte = 0;
    let u16Pos = 0;
    while (u16Pos < slice.length) {
      const cp = slice.codePointAt(u16Pos) ?? 0;
      let u16Step = cp > 0xffff ? 2 : 1;
      let byteStep = utf8CodePointByteLength(cp);
      if (cp === 0x0d && slice[u16Pos + 1] === '\n') {
        u16Step = 2;
        byteStep = 2;
      }
      const ch = slice.slice(u16Pos, u16Pos + u16Step);
      const srcBegin = span.sourceIndex + relByte;
      const dstBegin = span.destinationIndex + relByte;
      pairs.push({
        id: nextId++,
        hasChange: false,
        sourceText: ch,
        targetText: ch,
        srcUtf8Begin: srcBegin,
        srcUtf8End: srcBegin + byteStep,
        dstUtf8Begin: dstBegin,
        dstUtf8End: dstBegin + byteStep,
      });
      relByte += byteStep;
      u16Pos += u16Step;
    }
  }

  return pairs;
}

/**
 * Builds synchronized 2-way `TrackSegment[]` arrays for `Kana -> Tenji` and
 * `Tenji -> Hiragana`.
 */
export function buildTwoWayAlignment(
  sourceText: string,
  targetText: string,
  spans: readonly EditSpan[],
): TwoWayAlignment {
  const pairs = buildAlignedPairs(sourceText, targetText, spans);
  const sourceSegments: TrackSegment[] = [];
  const targetSegments: TrackSegment[] = [];

  for (const pair of pairs) {
    const isInsertedOrDeleted =
      pair.sourceText.length === 0 || pair.targetText.length === 0;
    if (pair.sourceText.length > 0) {
      sourceSegments.push({
        text: pair.sourceText,
        groupIds: [pair.id],
        isChanged: pair.hasChange,
        isInsertedOrDeleted,
        isSpace: isSpaceOnlySegment(pair.sourceText),
      });
    }
    if (pair.targetText.length > 0) {
      targetSegments.push({
        text: pair.targetText,
        groupIds: [pair.id],
        isChanged: pair.hasChange,
        isInsertedOrDeleted,
        isSpace: isSpaceOnlySegment(pair.targetText),
      });
    }
  }

  return {sourceSegments, targetSegments};
}

/**
 * Builds synchronized 3-way `TrackSegment[]` arrays across `rawInput`
 * (Japanese), `spacedKana` (Tenji Kana), and `tenji` (Unicode Braille).
 *
 * Uses common-boundary refinement on `spacedKana` UTF-8 offsets so that
 * hovering a multi-mora Kanji (`東` -> `とー` -> `⠞` + `⠒`), an individual
 * Kana (`きょ` -> `⠈⠪`), or an inserted Braille space (` ` -> `⠀`) highlights
 * all corresponding segments across all three tracks in lockstep.
 */
export function buildThreeWayAlignment(
  rawInput: string,
  spacedKana: string,
  tenji: string,
  jaToKanaSpans: readonly EditSpan[],
  kanaToTenjiSpans: readonly EditSpan[],
): ThreeWayAlignment {
  const step1Pairs = buildAlignedPairs(rawInput, spacedKana, jaToKanaSpans);
  const step2Pairs = buildAlignedPairs(spacedKana, tenji, kanaToTenjiSpans);
  const kanaMap = buildUtf8ToUtf16Map(spacedKana);

  // Collect all atomic highlight group IDs:
  // - Every fine Kana slice `[kBegin, kEnd)` gets its own groupId.
  // - Pure deletions in Step 1 (`dstUtf8Begin === dstUtf8End`) and pure
  //   insertions in Step 2 (`srcUtf8Begin === srcUtf8End`, e.g. `⠼` or `⠰`)
  //   also get dedicated groupIds; Step 2 prefix insertions additionally link
  //   to the immediately following Kana slice when present so hovering the
  //   number/word or its indicator remains discoverable.
  const boundarySet = new Set<number>([0, kanaMap.utf8ByteLength]);
  for (const p of step1Pairs) {
    boundarySet.add(p.dstUtf8Begin);
    boundarySet.add(p.dstUtf8End);
  }
  for (const p of step2Pairs) {
    boundarySet.add(p.srcUtf8Begin);
    boundarySet.add(p.srcUtf8End);
  }
  const boundaries = Array.from(boundarySet)
    .filter((b) => b >= 0 && b <= kanaMap.utf8ByteLength)
    .sort((a, b) => a - b);

  interface KanaSlice {
    readonly groupId: number;
    readonly begin: number;
    readonly end: number;
    readonly text: string;
  }

  let nextGroupId = 0;
  const kanaSlices: KanaSlice[] = [];
  for (let i = 0; i + 1 < boundaries.length; i++) {
    const begin = boundaries[i];
    const end = boundaries[i + 1];
    if (end > begin) {
      kanaSlices.push({
        groupId: nextGroupId++,
        begin,
        end,
        text: sliceByUtf8Range(spacedKana, kanaMap.utf8ToUtf16, begin, end),
      });
    }
  }

  const findOverlappingKanaGroupIds = (
    begin: number,
    end: number,
  ): number[] => {
    const ids: number[] = [];
    for (const ks of kanaSlices) {
      if (ks.begin < end && ks.end > begin) {
        ids.push(ks.groupId);
      }
    }
    return ids;
  };

  const sourceSegments: TrackSegment[] = [];
  const step1ChangedByKanaGroup = new Set<number>();
  const step1InsertedByKanaGroup = new Set<number>();

  for (const p1 of step1Pairs) {
    const overlapping =
      p1.dstUtf8End > p1.dstUtf8Begin
        ? findOverlappingKanaGroupIds(p1.dstUtf8Begin, p1.dstUtf8End)
        : [];
    if (p1.hasChange) {
      for (const gid of overlapping) {
        step1ChangedByKanaGroup.add(gid);
      }
    }
    if (p1.sourceText.length === 0) {
      for (const gid of overlapping) {
        step1InsertedByKanaGroup.add(gid);
      }
      continue;
    }
    const groupIds = overlapping.length > 0 ? overlapping : [nextGroupId++];
    sourceSegments.push({
      text: p1.sourceText,
      groupIds,
      isChanged: p1.hasChange,
      isInsertedOrDeleted: p1.dstUtf8Begin === p1.dstUtf8End,
      isSpace: isSpaceOnlySegment(p1.sourceText),
    });
  }

  const tenjiSegments: TrackSegment[] = [];
  const step2DeletedByKanaGroup = new Set<number>();

  for (const p2 of step2Pairs) {
    const overlapping =
      p2.srcUtf8End > p2.srcUtf8Begin
        ? findOverlappingKanaGroupIds(p2.srcUtf8Begin, p2.srcUtf8End)
        : [];
    if (p2.targetText.length === 0) {
      for (const gid of overlapping) {
        step2DeletedByKanaGroup.add(gid);
      }
      continue;
    }
    const isStep2Insertion = p2.srcUtf8Begin === p2.srcUtf8End;
    const groupIds = overlapping.length > 0 ? overlapping : [nextGroupId++];
    tenjiSegments.push({
      text: p2.targetText,
      groupIds,
      isChanged: p2.hasChange,
      isInsertedOrDeleted:
        isStep2Insertion ||
        overlapping.some((gid) => step1InsertedByKanaGroup.has(gid)),
      isSpace: isSpaceOnlySegment(p2.targetText),
    });
  }

  const kanaSegments: TrackSegment[] = kanaSlices.map((ks) => ({
    text: ks.text,
    groupIds: [ks.groupId],
    isChanged: step1ChangedByKanaGroup.has(ks.groupId),
    isInsertedOrDeleted:
      step1InsertedByKanaGroup.has(ks.groupId) ||
      step2DeletedByKanaGroup.has(ks.groupId),
    isSpace: isSpaceOnlySegment(ks.text),
  }));

  return {sourceSegments, kanaSegments, tenjiSegments};
}

const DECISION_HEADER_RE =
  /^(✔|✘)\s+(?:Whitespace|No whitespace)\s+before\s+\[(.*)\]:$/;
const CLASS_LINE_RE = /^([^\s=]+)=([^\s]+)\s+bias=([^\s]+)(?:\s+(.*))?$/;
const FEATURE_TOKEN_RE = /"((?:[^"\\]|\\.)*)"=([^\s]+)/g;

/**
 * Parses `whitespace_diagnostics` emitted by
 * `tenji::JapaneseToKanaForTenjiFromMecariPath` into structured MaxEnt
 * boundary decision records.
 */
export function parseWhitespaceDiagnostics(
  rawDiagnostics: string,
): WhitespaceDecision[] {
  const trimmed = rawDiagnostics.trim();
  if (trimmed.length === 0) {
    return [];
  }

  const decisions: WhitespaceDecision[] = [];
  let currentInserted = false;
  let currentTarget = '';
  let currentClasses: WhitespaceClassScore[] = [];
  let currentNotes: string[] = [];
  let hasCurrent = false;

  const flushCurrent = (): void => {
    if (!hasCurrent) {
      return;
    }
    decisions.push({
      inserted: currentInserted,
      target: currentTarget,
      classes: currentClasses,
      note: currentNotes.join(' '),
    });
    currentClasses = [];
    currentNotes = [];
    hasCurrent = false;
  };

  for (const rawLine of rawDiagnostics.split('\n')) {
    const line = rawLine.trim();
    if (line.length === 0) {
      continue;
    }
    const headerMatch = DECISION_HEADER_RE.exec(line);
    if (headerMatch !== null) {
      flushCurrent();
      hasCurrent = true;
      currentInserted = headerMatch[1] === '✔';
      currentTarget = headerMatch[2];
      continue;
    }
    if (!hasCurrent) {
      hasCurrent = true;
      currentInserted = false;
      currentTarget = '';
    }
    const classMatch = CLASS_LINE_RE.exec(line);
    if (classMatch !== null) {
      const className = classMatch[1];
      const totalScore = classMatch[2];
      const bias = classMatch[3];
      const rest = classMatch[4] ?? '';
      const features: Array<{readonly name: string; readonly weight: string}> =
        [];
      FEATURE_TOKEN_RE.lastIndex = 0;
      let featMatch: RegExpExecArray | null;
      while ((featMatch = FEATURE_TOKEN_RE.exec(rest)) !== null) {
        features.push({
          name: featMatch[1],
          weight: featMatch[2],
        });
      }
      currentClasses.push({
        className,
        totalScore,
        bias,
        features,
      });
    } else {
      currentNotes.push(line);
    }
  }
  flushCurrent();

  return decisions;
}
