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
  DEFAULT_MODE,
  getModeSpec,
  ModeInputState,
  parseDemoMode,
} from './mode_input_state';

describe('mode_input_state', () => {
  it('parses valid demo modes with underscores or hyphens', () => {
    expect(parseDemoMode('ja_to_tenji')).toBe('ja_to_tenji');
    expect(parseDemoMode('kana-to-tenji')).toBe('kana_to_tenji');
    expect(parseDemoMode('tenji-to-kana')).toBe('tenji_to_kana');
    expect(parseDemoMode('unknown')).toBeNull();
    expect(parseDemoMode('')).toBeNull();
    expect(parseDemoMode(null)).toBeNull();
    expect(parseDemoMode(undefined)).toBeNull();
  });

  it('initializes every tab with its own default sample', () => {
    const state = new ModeInputState();
    expect(state.activeMode).toBe(DEFAULT_MODE);
    expect(state.currentInput).toBe(getModeSpec('ja_to_tenji').defaultSample);
    expect(state.getInput('kana_to_tenji')).toBe(
      getModeSpec('kana_to_tenji').defaultSample,
    );
    expect(state.getInput('tenji_to_kana')).toBe(
      getModeSpec('tenji_to_kana').defaultSample,
    );
  });

  it('applies explicit initial input only to the initial tab', () => {
    const state = new ModeInputState('kana_to_tenji', 'とーきょーの　23く');
    expect(state.activeMode).toBe('kana_to_tenji');
    expect(state.currentInput).toBe('とーきょーの　23く');
    expect(state.getInput('ja_to_tenji')).toBe(
      getModeSpec('ja_to_tenji').defaultSample,
    );
    expect(state.getInput('tenji_to_kana')).toBe(
      getModeSpec('tenji_to_kana').defaultSample,
    );
  });

  it('preserves an explicit empty initial input only on the initial tab', () => {
    const state = new ModeInputState('kana_to_tenji', '');
    expect(state.activeMode).toBe('kana_to_tenji');
    expect(state.currentInput).toBe('');
    expect(state.getInput('ja_to_tenji')).toBe(
      getModeSpec('ja_to_tenji').defaultSample,
    );
    expect(state.getInput('tenji_to_kana')).toBe(
      getModeSpec('tenji_to_kana').defaultSample,
    );
  });

  it('keeps edited inputs isolated per tab and restores them when switching back', () => {
    const state = new ModeInputState('ja_to_tenji');
    state.setCurrentInput('東京の23区');

    // Switching to Kana -> Tenji shows Kana's default sample, not Japanese text.
    expect(state.switchMode('kana_to_tenji')).toBe(
      getModeSpec('kana_to_tenji').defaultSample,
    );
    expect(state.activeMode).toBe('kana_to_tenji');

    // Editing Kana -> Tenji does not overwrite Japanese -> Tenji or Tenji -> Hiragana.
    state.setCurrentInput('とーきょーの　23く');
    expect(state.switchMode('tenji_to_kana')).toBe(
      getModeSpec('tenji_to_kana').defaultSample,
    );
    state.setCurrentInput('⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩');

    // Returning to each tab restores its own input.
    expect(state.switchMode('ja_to_tenji')).toBe('東京の23区');
    expect(state.switchMode('kana_to_tenji')).toBe('とーきょーの　23く');
    expect(state.switchMode('tenji_to_kana')).toBe('⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩');
  });

  it('saves an unsynced input snapshot including empty string on switchMode', () => {
    const state = new ModeInputState('ja_to_tenji');
    expect(state.switchMode('tenji_to_kana', '新幹線')).toBe(
      getModeSpec('tenji_to_kana').defaultSample,
    );
    expect(state.getInput('ja_to_tenji')).toBe('新幹線');
    expect(state.switchMode('ja_to_tenji', '')).toBe('新幹線');
    expect(state.getInput('tenji_to_kana')).toBe('');
    expect(state.switchMode('tenji_to_kana', '')).toBe('');
    expect(state.getInput('ja_to_tenji')).toBe('');
  });

  it('keeps cleared empty input per tab without clearing other tabs', () => {
    const state = new ModeInputState('ja_to_tenji');
    state.setCurrentInput('');

    expect(state.switchMode('kana_to_tenji')).toBe(
      getModeSpec('kana_to_tenji').defaultSample,
    );
    expect(state.switchMode('ja_to_tenji')).toBe('');
  });

  it('handles startup fallback without carrying default Japanese text into Kana mode', () => {
    const state = new ModeInputState('ja_to_tenji');
    expect(
      state.fallbackInitialMode('kana_to_tenji', {transferCurrentInput: false}),
    ).toBe(getModeSpec('kana_to_tenji').defaultSample);
    expect(state.activeMode).toBe('kana_to_tenji');
    expect(state.getInput('ja_to_tenji')).toBe(
      getModeSpec('ja_to_tenji').defaultSample,
    );
  });

  it('transfers explicit URL input on startup fallback and resets the outgoing mode', () => {
    const state = new ModeInputState('ja_to_tenji', 'とーきょー');
    expect(
      state.fallbackInitialMode('kana_to_tenji', {transferCurrentInput: true}),
    ).toBe('とーきょー');
    expect(state.activeMode).toBe('kana_to_tenji');
    expect(state.getInput('ja_to_tenji')).toBe(
      getModeSpec('ja_to_tenji').defaultSample,
    );
    expect(state.getInput('tenji_to_kana')).toBe(
      getModeSpec('tenji_to_kana').defaultSample,
    );
  });

  it('transfers an explicit empty input on startup fallback', () => {
    const state = new ModeInputState('ja_to_tenji', '');
    expect(
      state.fallbackInitialMode('kana_to_tenji', {transferCurrentInput: true}),
    ).toBe('');
    expect(state.activeMode).toBe('kana_to_tenji');
    expect(state.getInput('ja_to_tenji')).toBe(
      getModeSpec('ja_to_tenji').defaultSample,
    );
  });

  it('keeps current input when fallbackInitialMode targets the already active mode', () => {
    const state = new ModeInputState('kana_to_tenji', 'とーきょー');
    expect(
      state.fallbackInitialMode('kana_to_tenji', {transferCurrentInput: true}),
    ).toBe('とーきょー');
    expect(state.activeMode).toBe('kana_to_tenji');
    expect(state.currentInput).toBe('とーきょー');
  });

  it('updates only the navigated tab on URL popstate navigation', () => {
    const state = new ModeInputState('ja_to_tenji');
    state.setCurrentInput('東京の23区');

    expect(state.applyUrlNavigation('kana_to_tenji', 'あさから')).toBe(
      'あさから',
    );
    expect(state.activeMode).toBe('kana_to_tenji');
    expect(state.getInput('ja_to_tenji')).toBe('東京の23区');

    // Navigating to an explicit empty ?input= clears only that tab.
    expect(state.applyUrlNavigation('kana_to_tenji', '')).toBe('');
    expect(state.getInput('ja_to_tenji')).toBe('東京の23区');

    // Navigating to a URL without an explicit input resets only that tab to its default.
    expect(state.applyUrlNavigation('kana_to_tenji')).toBe(
      getModeSpec('kana_to_tenji').defaultSample,
    );
    expect(state.getInput('ja_to_tenji')).toBe('東京の23区');
  });
});
