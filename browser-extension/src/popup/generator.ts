// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import { request, type GeneratorOptions } from '../shared/contract';
import { copyBadge, el, icon, paneTitle, showCopied, strengthFromBits, strengthLabel, switchRow, type PopupEnv } from './kit';

function tinted(password: string): HTMLElement {
  const out = el('span', 'gen-password-text');
  for (const char of password) {
    const kind = /[0-9]/.test(char) ? 'pw-digit' : /[^A-Za-z0-9]/.test(char) ? 'pw-symbol' : 'pw-letter';
    out.append(el('span', kind, char));
  }
  return out;
}

function strengthSegments(bits: number): number {
  return 1 + [36, 52, 72, 95].filter(threshold => bits >= threshold).length;
}

function updateRangeFill(range: HTMLInputElement, min: number, max: number): void {
  const val = Number(range.value);
  const pct = max > min ? ((val - min) / (max - min)) * 100 : 0;
  range.style.setProperty('--range-pct', `${Math.min(100, Math.max(0, pct)).toFixed(1)}%`);
}

function sliderRow(
  id: string,
  label: string,
  min: number,
  max: number,
  value: number,
  onChange: (value: number) => void,
): { row: HTMLElement; range: HTMLInputElement; number: HTMLInputElement } {
  const range = el('input', 'qafl-range gen-range');
  range.id = `${id}-range`;
  range.type = 'range';
  range.min = String(min);
  range.max = String(max);
  range.value = String(value);
  updateRangeFill(range, min, max);

  const number = el('input', 'gen-number tech');
  number.id = `${id}-number`;
  number.type = 'number';
  number.min = String(min);
  number.max = String(max);
  number.value = String(value);
  number.setAttribute('aria-label', label);

  const clamp = (raw: number) => Math.min(max, Math.max(min, Math.trunc(raw) || min));
  range.addEventListener('input', () => {
    const next = clamp(Number(range.value));
    number.value = String(next);
    updateRangeFill(range, min, max);
    onChange(next);
  });
  number.addEventListener('change', () => {
    const next = clamp(Number(number.value));
    number.value = String(next);
    range.value = String(next);
    updateRangeFill(range, min, max);
    onChange(next);
  });

  const caption = el('label', 'gen-slider-label', label);
  caption.htmlFor = range.id;
  const header = el('div', 'gen-slider-head', caption, number);
  return { row: el('div', 'line gen-slider-row', header, range), range, number };
}

/**
 * The password generator, in the small popup.
 * Passwords come from the background `generate` request.
 */
export function renderGenerator(
  container: HTMLElement,
  env: PopupEnv,
  defaults: GeneratorOptions,
  /** The page in the tab can take a password; without one, copying is the main thing to do. */
  canFill = true,
): () => void {
  let disposed = false;
  const options: GeneratorOptions = { ...defaults };
  container.className = 'pane generator-pane';
  container.setAttribute('aria-label', env.t('makePassword'));

  let sequence = 0;
  let current = '';

  const again = el('button', 'quiet icon-button gen-again', icon('refresh', 17));
  again.type = 'button';
  again.id = 'gen-regenerate';
  again.setAttribute('aria-label', env.t('genRegenerate'));
  again.title = env.t('genRegenerate');

  // The password, whole, and how strong it is
  const output = el('div', 'gen-output');
  output.dir = 'ltr';

  const bar = el('div', 'strength-bar');
  bar.setAttribute('role', 'meter');
  bar.setAttribute('aria-valuemin', '0');
  bar.setAttribute('aria-valuemax', '128');

  const strengthWord = el('span', 'detail-strength gen-strength-word');
  const bitsLabel = el('span', 'gen-bits tech');
  const strengthRow = el('div', 'gen-strength', bar, strengthWord, bitsLabel);
  const outputCard = el('div', 'gen-card', el('div', 'gen-line', output, again), strengthRow);

  const regenerate = () => {
    options.length = Math.min(64, Math.max(8, Math.trunc(options.length) || 20));
    options.words = Math.min(10, Math.max(3, Math.trunc(options.words) || 4));
    const mine = ++sequence;
    env.persistGenerator({ ...options });
    void request('generate', { options: { ...options } })
      .then(result => {
        if (disposed || mine !== sequence) return;
        current = result.password;
        output.replaceChildren(tinted(result.password));
        const filled = strengthSegments(result.strengthBits);
        const level = strengthFromBits(result.strengthBits);
        bar.setAttribute('aria-valuenow', String(Math.round(result.strengthBits)));
        bar.dataset.level = level;
        bar.setAttribute('aria-label', env.t('genStrength', { bits: Math.round(result.strengthBits) }));
        bar.replaceChildren(...Array.from({ length: 5 }, (_, i) => el('span', i < filled ? 'active' : '')));
        strengthWord.dataset.level = level;
        strengthWord.textContent = strengthLabel(level, env.t);
        bitsLabel.textContent = env.t('genStrength', { bits: Math.round(result.strengthBits) });
      })
      .catch(() => {
        if (!disposed && mine === sequence) env.toast(env.t('generateError'), true);
      });
  };

  again.addEventListener('click', regenerate);

  const passwordMode = el('button', 'gen-mode');
  passwordMode.type = 'button';
  passwordMode.id = 'gen-mode-password';
  const passphraseMode = el('button', 'gen-mode');
  passphraseMode.type = 'button';
  passphraseMode.id = 'gen-mode-passphrase';

  const length = sliderRow('gen-length', env.t('genLength'), 8, 64, options.length, value => {
    options.length = value;
    regenerate();
  });
  const passwordFields = el(
    'div',
    'group gen-fields',
    length.row,
    switchRow('gen-letters', env.t('genLetters'), options.letters, checked => {
      options.letters = checked;
      regenerate();
    }),
    switchRow('gen-digits', env.t('genDigits'), options.digits, checked => {
      options.digits = checked;
      regenerate();
    }),
    switchRow('gen-symbols', env.t('genSymbols'), options.symbols, checked => {
      options.symbols = checked;
      regenerate();
    }),
    switchRow('gen-avoid', env.t('genAvoidLookAlikes'), options.avoidLookAlikes, checked => {
      options.avoidLookAlikes = checked;
      regenerate();
    }, env.t('genAvoidHint')),
  );

  const words = sliderRow('gen-words', env.t('genWords'), 3, 10, options.words, value => {
    options.words = value;
    regenerate();
  });
  const separator = el('input', 'gen-separator tech');
  separator.id = 'gen-separator';
  separator.type = 'text';
  separator.value = options.separator;
  separator.maxLength = 8;
  separator.spellcheck = false;
  separator.addEventListener('input', () => {
    options.separator = separator.value;
    regenerate();
  });
  const sepLabel = el('label', 'line-text', env.t('genSeparator'));
  sepLabel.htmlFor = separator.id;
  const separatorRow = el('div', 'line', sepLabel, separator);

  const passphraseFields = el(
    'div',
    'group gen-fields',
    words.row,
    separatorRow,
    switchRow('gen-capitalise', env.t('genCapitalise'), options.capitalize, checked => {
      options.capitalize = checked;
      regenerate();
    }),
  );
  passphraseFields.hidden = options.mode !== 'passphrase';

  const paintModes = () => {
    passwordMode.setAttribute('aria-pressed', String(options.mode === 'password'));
    passphraseMode.setAttribute('aria-pressed', String(options.mode === 'passphrase'));
    passwordMode.textContent = env.t('genPassword');
    passphraseMode.textContent = env.t('genPassphrase');
    passwordFields.hidden = options.mode !== 'password';
    passphraseFields.hidden = options.mode !== 'passphrase';
  };
  passwordMode.addEventListener('click', () => {
    options.mode = 'password';
    paintModes();
    regenerate();
  });
  passphraseMode.addEventListener('click', () => {
    options.mode = 'passphrase';
    paintModes();
    regenerate();
  });
  paintModes();

  const segmented = el('div', 'gen-segmented', passphraseMode, passwordMode);
  segmented.setAttribute('role', 'group');
  segmented.setAttribute('aria-label', env.t('genKind'));

  const copy = el('button', canFill ? 'quiet gen-copy' : 'primary gen-copy', copyBadge(), env.t('copy'));
  copy.type = 'button';
  copy.id = 'gen-copy';
  copy.addEventListener('click', () => {
    void env.copyText(current, 'password')
      .then(() => showCopied(copy))
      .catch(() => env.toast(env.t('copyError'), true));
  });

  const fill = el('button', 'primary gen-fill', env.t('genFill'));
  fill.type = 'button';
  fill.id = 'gen-fill';
  fill.addEventListener('click', () => {
    void env.fillGenerated(current).catch(() => env.toast(env.t('fillError'), true));
  });

  const actions = el('div', 'pane-actions', ...(canFill ? [fill, copy] : [copy]));
  container.replaceChildren(
    paneTitle([env.t('makePassword')], env.t('back'), () => env.goHome()),
    el('div', 'pane-scroll', outputCard, segmented, passwordFields, passphraseFields), actions);
  regenerate();

  return () => {
    disposed = true;
  };
}
