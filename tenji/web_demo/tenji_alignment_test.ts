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

import {
  BRAILLE_SPACE,
  buildAlignedPairs,
  buildThreeWayAlignment,
  buildTwoWayAlignment,
  buildUtf8ToUtf16Map,
  EditsLike,
  EditSpan,
  extractEditSpans,
  isSpaceOnlySegment,
  parseWhitespaceDiagnostics,
} from './tenji_alignment';

function makeFakeEdits(spans: readonly EditSpan[]): {
  edits: EditsLike;
  deletedHandles: number;
} {
  let deletedHandles = 0;
  return {
    get deletedHandles() {
      return deletedHandles;
    },
    edits: {
      getFineIterator() {
        let idx = -1;
        return {
          next() {
            idx++;
            const hasMore = idx < spans.length;
            return {
              ok: true,
              value: hasMore,
              status: {
                message: '',
                delete() {
                  deletedHandles++;
                },
              },
              delete() {
                deletedHandles++;
              },
            };
          },
          hasChange() {
            return spans[idx].hasChange;
          },
          sourceIndex() {
            return spans[idx].sourceIndex;
          },
          oldLength() {
            return spans[idx].oldLength;
          },
          destinationIndex() {
            return spans[idx].destinationIndex;
          },
          newLength() {
            return spans[idx].newLength;
          },
          delete() {
            deletedHandles++;
          },
        };
      },
    },
  };
}

describe('tenji_alignment', () => {
  it('maps UTF-8 byte offsets to UTF-16 indices across ASCII, BMP, and astral code points', () => {
    const text = 'A東𠮟2';
    // UTF-8 bytes: 'A' (1) + '東' (3) + '𠮟' (4, UTF-16 length 2) + '2' (1) = 9
    const {utf8ByteLength, utf8ToUtf16} = buildUtf8ToUtf16Map(text);
    expect(utf8ByteLength).toBe(9);
    expect(utf8ToUtf16[0]).toBe(0);
    expect(utf8ToUtf16[1]).toBe(1);
    expect(utf8ToUtf16[4]).toBe(2);
    expect(utf8ToUtf16[8]).toBe(4);
    expect(utf8ToUtf16[9]).toBe(5);
  });

  it('extracts EditSpan[] and deterministically deletes all Embind handles', () => {
    const fake = makeFakeEdits([
      {
        hasChange: true,
        sourceIndex: 0,
        oldLength: 3,
        destinationIndex: 0,
        newLength: 6,
      },
      {
        hasChange: false,
        sourceIndex: 3,
        oldLength: 3,
        destinationIndex: 6,
        newLength: 3,
      },
    ]);
    const extracted = extractEditSpans(fake.edits);
    expect(extracted.changeCount).toBe(1);
    expect(extracted.spans.length).toBe(2);
    // 3 step handles (2 true + 1 terminal false) + 1 iterator handle = 4
    expect(fake.deletedHandles).toBe(4);
  });

  it('splits unchanged runs into per-character pairs in buildAlignedPairs', () => {
    // "東京23" -> "とーきょー23" (coarse 東京 + unchanged 23)
    const pairs = buildAlignedPairs('東京23', 'とーきょー23', [
      {
        hasChange: true,
        sourceIndex: 0,
        oldLength: 6,
        destinationIndex: 0,
        newLength: 15,
      },
      {
        hasChange: false,
        sourceIndex: 6,
        oldLength: 2,
        destinationIndex: 15,
        newLength: 2,
      },
    ]);
    expect(pairs.map((p) => [p.sourceText, p.targetText])).toEqual([
      ['東京', 'とーきょー'],
      ['2', '2'],
      ['3', '3'],
    ]);
  });

  it('builds synchronized 3-way segments for 東京の23区 -> とーきょーの　23く -> ⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩', () => {
    const raw = '東京の23区';
    const kana = 'とーきょーの　23く';
    const tenji = `⠞⠒⠈⠪⠒⠎${BRAILLE_SPACE}⠼⠃⠉⠩`;

    // Step 1: 東(3)->とー(6), 京(3)->きょー(9), の(3)->の(3), ""(0)->"　"(3), 23(2)->23(2), 区(3)->く(3)
    const step1: EditSpan[] = [
      {
        hasChange: true,
        sourceIndex: 0,
        oldLength: 3,
        destinationIndex: 0,
        newLength: 6,
      },
      {
        hasChange: true,
        sourceIndex: 3,
        oldLength: 3,
        destinationIndex: 6,
        newLength: 9,
      },
      {
        hasChange: false,
        sourceIndex: 6,
        oldLength: 3,
        destinationIndex: 15,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 9,
        oldLength: 0,
        destinationIndex: 18,
        newLength: 3,
      },
      {
        hasChange: false,
        sourceIndex: 9,
        oldLength: 2,
        destinationIndex: 21,
        newLength: 2,
      },
      {
        hasChange: true,
        sourceIndex: 11,
        oldLength: 3,
        destinationIndex: 23,
        newLength: 3,
      },
    ];

    // Step 2: と(3)->⠞(3), ー(3)->⠒(3), きょ(6)->⠈⠪(6), ー(3)->⠒(3), の(3)->⠎(3),
    // "　"(3)->⠀(3), ""(0)->⠼(3), 2(1)->⠃(3), 3(1)->⠉(3), く(3)->⠩(3)
    const step2: EditSpan[] = [
      {
        hasChange: true,
        sourceIndex: 0,
        oldLength: 3,
        destinationIndex: 0,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 3,
        oldLength: 3,
        destinationIndex: 3,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 6,
        oldLength: 6,
        destinationIndex: 6,
        newLength: 6,
      },
      {
        hasChange: true,
        sourceIndex: 12,
        oldLength: 3,
        destinationIndex: 12,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 15,
        oldLength: 3,
        destinationIndex: 15,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 18,
        oldLength: 3,
        destinationIndex: 18,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 21,
        oldLength: 0,
        destinationIndex: 21,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 21,
        oldLength: 1,
        destinationIndex: 24,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 22,
        oldLength: 1,
        destinationIndex: 27,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 23,
        oldLength: 3,
        destinationIndex: 30,
        newLength: 3,
      },
    ];

    const aligned = buildThreeWayAlignment(raw, kana, tenji, step1, step2);
    expect(aligned.sourceSegments.map((s) => s.text).join('')).toBe(raw);
    expect(aligned.kanaSegments.map((s) => s.text).join('')).toBe(kana);
    expect(aligned.tenjiSegments.map((s) => s.text).join('')).toBe(tenji);

    // "東" in source shares group IDs with both "と" and "ー" in kana and "⠞" and "⠒" in tenji.
    const higashiIds = aligned.sourceSegments[0].groupIds;
    expect(higashiIds.length).toBe(2);
    expect(aligned.kanaSegments[0].groupIds).toEqual([higashiIds[0]]);
    expect(aligned.kanaSegments[1].groupIds).toEqual([higashiIds[1]]);
    expect(aligned.tenjiSegments[0].groupIds).toEqual([higashiIds[0]]);
    expect(aligned.tenjiSegments[1].groupIds).toEqual([higashiIds[1]]);

    // Inserted full-width space "　" in kana shares group ID with Braille blank cell "⠀" in tenji.
    const spaceKanaSeg = aligned.kanaSegments.find((s) => s.text === '　');
    const spaceTenjiSeg = aligned.tenjiSegments.find(
      (s) => s.text === BRAILLE_SPACE,
    );
    expect(spaceKanaSeg).toBeDefined();
    expect(spaceTenjiSeg).toBeDefined();
    expect(spaceKanaSeg!.isSpace).toBeTrue();
    expect(spaceTenjiSeg!.isSpace).toBeTrue();
    expect(
      spaceSpaceGroupMatch(spaceKanaSeg!.groupIds, spaceTenjiSeg!.groupIds),
    ).toBeTrue();
  });

  it('never marks unspaced Japanese compound segments as spaces when Braille inserts whitespace', () => {
    // "株式会社" (no spaces) -> "かぶしき　がいしゃ" -> "⠡⠋⠩⠷⠀⠡⠄⠃⠩ゃ"
    const raw = '株式会社';
    const kana = 'かぶしき　がいしゃ';
    const tenji = `⠡⠋⠩⠷${BRAILLE_SPACE}⠡⠄⠃⠩ゃ`;
    const step1: EditSpan[] = [
      {
        hasChange: true,
        sourceIndex: 0,
        oldLength: 6,
        destinationIndex: 0,
        newLength: 12,
      },
      {
        hasChange: true,
        sourceIndex: 6,
        oldLength: 0,
        destinationIndex: 12,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 6,
        oldLength: 6,
        destinationIndex: 15,
        newLength: 12,
      },
    ];
    const step2: EditSpan[] = [
      {
        hasChange: true,
        sourceIndex: 0,
        oldLength: 12,
        destinationIndex: 0,
        newLength: 12,
      },
      {
        hasChange: true,
        sourceIndex: 12,
        oldLength: 3,
        destinationIndex: 12,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 15,
        oldLength: 12,
        destinationIndex: 15,
        newLength: 15,
      },
    ];

    const aligned = buildThreeWayAlignment(raw, kana, tenji, step1, step2);
    expect(aligned.sourceSegments.map((s) => s.text)).toEqual(['株式', '会社']);
    expect(aligned.sourceSegments.some((s) => s.isSpace)).toBeFalse();
    expect(
      aligned.kanaSegments.filter((s) => s.isSpace).map((s) => s.text),
    ).toEqual(['　']);
    expect(
      aligned.tenjiSegments.filter((s) => s.isSpace).map((s) => s.text),
    ).toEqual([BRAILLE_SPACE]);
  });

  it('builds 2-way segments and preserves pure Braille textContent', () => {
    const tenji = `⠞⠒${BRAILLE_SPACE}⠁`;
    const kana = 'とー　あ';
    const twoWay = buildTwoWayAlignment(tenji, kana, [
      {
        hasChange: true,
        sourceIndex: 0,
        oldLength: 6,
        destinationIndex: 0,
        newLength: 6,
      },
      {
        hasChange: true,
        sourceIndex: 6,
        oldLength: 3,
        destinationIndex: 6,
        newLength: 3,
      },
      {
        hasChange: true,
        sourceIndex: 9,
        oldLength: 3,
        destinationIndex: 9,
        newLength: 3,
      },
    ]);
    expect(twoWay.sourceSegments.map((s) => s.text).join('')).toBe(tenji);
    expect(twoWay.targetSegments.map((s) => s.text).join('')).toBe(kana);
    expect(isSpaceOnlySegment(BRAILLE_SPACE)).toBeTrue();
    expect(isSpaceOnlySegment('　')).toBeTrue();
    expect(isSpaceOnlySegment('あ')).toBeFalse();
  });

  it('parses MaxEnt whitespace insertion diagnostics and special-case notes', () => {
    const rawDiag = [
      '✘ No whitespace before [の]:',
      'No=0 bias=0',
      'Yes=-3.1 bias=-0.4 "prev_pron=きょー"=-1.5 "curr_surface=の"=-1.2',
      '✔ Whitespace before [23]:',
      'Yes=2.4 bias=-0.4 "prev_surface=の"=1.6 "curr_script=Number"=1.2',
      'No=0 bias=0',
      '✔ Whitespace before [次]:',
      'Special case replacement requires a space.',
    ].join('\n');

    const decisions = parseWhitespaceDiagnostics(rawDiag);
    expect(decisions.length).toBe(3);

    expect(decisions[0].inserted).toBeFalse();
    expect(decisions[0].target).toBe('の');
    expect(decisions[0].classes[0].className).toBe('No');
    expect(decisions[0].classes[1].features).toEqual([
      {name: 'prev_pron=きょー', weight: '-1.5'},
      {name: 'curr_surface=の', weight: '-1.2'},
    ]);

    expect(decisions[1].inserted).toBeTrue();
    expect(decisions[1].target).toBe('23');
    expect(decisions[1].classes[0].className).toBe('Yes');
    expect(decisions[1].classes[0].totalScore).toBe('2.4');

    expect(decisions[2].inserted).toBeTrue();
    expect(decisions[2].target).toBe('次');
    expect(decisions[2].note).toBe(
      'Special case replacement requires a space.',
    );
  });
});

function spaceSpaceGroupMatch(
  a: readonly number[],
  b: readonly number[],
): boolean {
  return a.length === b.length && a.every((v, idx) => v === b[idx]);
}
