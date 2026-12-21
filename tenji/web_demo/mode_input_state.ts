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
 * Conversion mode definitions and per-tab input state management for the Tenji
 * WebAssembly demo.
 */

/** Supported interactive conversion modes in the Tenji web demo. */
export type DemoMode = 'ja_to_tenji' | 'kana_to_tenji' | 'tenji_to_kana';

/** UI metadata and default sample text for a conversion mode tab. */
export interface ModeSpec {
  readonly id: DemoMode;
  readonly label: string;
  readonly badge: string;
  readonly inputLabel: string;
  readonly placeholder: string;
  readonly defaultSample: string;
  readonly alignedSourceLabel: string;
}

/** Ordered list of conversion mode tabs shown in the demo switcher. */
export const MODES: readonly ModeSpec[] = [
  {
    id: 'ja_to_tenji',
    label: 'Japanese → Tenji',
    badge: 'mecari_tenji + ja_tenji_whitespace',
    inputLabel: 'Japanese input',
    placeholder: '日本語のテキストを入力してください…',
    defaultSample: '３月１日は朝からよく晴れている。',
    alignedSourceLabel: 'Aligned Japanese',
  },
  {
    id: 'kana_to_tenji',
    label: 'Kana → Tenji',
    badge: 'embedded rules (no models)',
    inputLabel: 'Spaced kana input',
    placeholder:
      '分かち書きされた仮名を入力してください（例: とーきょーの　23く）…',
    defaultSample: 'きょーわ　あさから　よく　はれて　いる。',
    alignedSourceLabel: 'Aligned kana',
  },
  {
    id: 'tenji_to_kana',
    label: 'Tenji → Hiragana',
    badge: 'embedded rules (no models)',
    inputLabel: 'Tenji Braille input',
    placeholder:
      '点字（Unicode Braille）を入力してください（例: ⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩）…',
    defaultSample: '⠈⠪⠒⠄⠀⠁⠱⠡⠑⠀⠜⠩⠀⠥⠛⠟⠀⠃⠙⠲',
    alignedSourceLabel: 'Aligned Tenji',
  },
];

/** Default conversion mode when no `mode` URL parameter is provided. */
export const DEFAULT_MODE: DemoMode = 'ja_to_tenji';

/**
 * Parses a raw conversion mode identifier (accepting either underscores or
 * hyphens) into a validated `DemoMode`, or `null` if unrecognized.
 */
export function parseDemoMode(raw: string | null | undefined): DemoMode | null {
  if (!raw) {
    return null;
  }
  const normalized = raw.replace(/-/g, '_');
  if (
    normalized === 'ja_to_tenji' ||
    normalized === 'kana_to_tenji' ||
    normalized === 'tenji_to_kana'
  ) {
    return normalized;
  }
  return null;
}

/** Returns the `ModeSpec` for `modeId`, falling back to the default mode. */
export function getModeSpec(modeId: DemoMode): ModeSpec {
  return MODES.find((m) => m.id === modeId) ?? MODES[0];
}

/**
 * Tracks independent input text for each conversion mode tab.
 *
 * Each mode starts with its own built-in sample text. Editing or clearing the
 * input only affects the active mode, and switching tabs restores the target
 * mode's last input instead of carrying text across conversion modes.
 */
export class ModeInputState {
  private active: DemoMode;
  private readonly inputsByMode: Map<DemoMode, string>;

  constructor(initialMode: DemoMode = DEFAULT_MODE, explicitInput?: string) {
    this.active = initialMode;
    this.inputsByMode = new Map<DemoMode, string>(
      MODES.map((m) => [m.id, m.defaultSample]),
    );
    if (explicitInput !== undefined) {
      this.inputsByMode.set(initialMode, explicitInput);
    }
  }

  get activeMode(): DemoMode {
    return this.active;
  }

  get currentInput(): string {
    return this.getInput(this.active);
  }

  getInput(mode: DemoMode): string {
    return this.inputsByMode.get(mode) ?? getModeSpec(mode).defaultSample;
  }

  /** Updates the stored input for the currently active tab. */
  setCurrentInput(value: string): void {
    this.inputsByMode.set(this.active, value);
  }

  /**
   * Switches to `nextMode`, optionally saving `currentInputSnapshot` into the
   * outgoing mode first, and returns the incoming mode's stored input.
   */
  switchMode(nextMode: DemoMode, currentInputSnapshot?: string): string {
    if (currentInputSnapshot !== undefined) {
      this.inputsByMode.set(this.active, currentInputSnapshot);
    }
    this.active = nextMode;
    return this.getInput(nextMode);
  }

  /**
   * Falls back from the initial mode when its models are unavailable at
   * startup. When `transferCurrentInput` is true (e.g. an explicit `?input=`
   * URL parameter with no `?mode=`, or text typed before probing finished),
   * moves the active input to `fallbackMode` and resets the outgoing mode to
   * its default sample.
   */
  fallbackInitialMode(
    fallbackMode: DemoMode,
    {transferCurrentInput}: {readonly transferCurrentInput: boolean},
  ): string {
    const previousMode = this.active;
    if (previousMode === fallbackMode) {
      return this.getInput(fallbackMode);
    }
    if (transferCurrentInput) {
      this.inputsByMode.set(fallbackMode, this.getInput(previousMode));
      this.inputsByMode.set(
        previousMode,
        getModeSpec(previousMode).defaultSample,
      );
    }
    this.active = fallbackMode;
    return this.getInput(fallbackMode);
  }

  /**
   * Applies URL navigation state (e.g. on `popstate`), updating only the
   * target mode's input while preserving other tabs' inputs.
   */
  applyUrlNavigation(mode: DemoMode, explicitInput?: string): string {
    this.active = mode;
    this.inputsByMode.set(
      mode,
      explicitInput !== undefined
        ? explicitInput
        : getModeSpec(mode).defaultSample,
    );
    return this.getInput(mode);
  }
}
