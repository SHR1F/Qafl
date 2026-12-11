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
import { el, icon, type PopupEnv } from './kit';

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

function sliderRow(
  id: string,
  label: string,
  min: number,
  max: number,
  value: number,
  onChange: (value: number) => void,
): { row: HTMLElement; range: HTMLInputElement; number: HTMLInputElement } {
  const range = el('input', 'gen-range');
  range.id = `${id}-range`;
  range.type = 'range';
  range.min = String(min);
  range.max = String(max);
  range.value = String(value);
  const number = el('input', 'gen-number');
  number.id = `${id}-number`;
  number.type = 'number';
  number.min = String(min);
  number.max = String(max);
  number.value = String(value);
  const clamp = (raw: number) => Math.min(max, Math.max(min, Math.trunc(raw) || min));
  range.addEventListener('input', () => {
    number.value = range.value;
    onChange(clamp(Number(range.value)));
  });
  number.addEventListener('change', () => {
    const next = clamp(Number(number.value));
    number.value = String(next);
    range.value = String(next);
    onChange(next);
  });
  const caption = el('label', 'gen-slider-label', label);
  caption.htmlFor = range.id;
  return { row: el('div', 'gen-slider-row', caption, range, number), range, number };
}

function toggleRow(id: string, label: string, checked: boolean, onChange: (checked: boolean) => void): HTMLElement {
  const input = el('input', 'gen-toggle');
  input.id = id;
  input.type = 'checkbox';
  input.checked = checked;
  input.addEventListener('change', () => onChange(input.checked));
  const text = el('label', '', label);
  text.htmlFor = id;
  return el('div', 'gen-toggle-row', text, input);
}

/** The generator tab. Passwords come from the background `generate` request. */
export function renderGenerator(
  container: HTMLElement,
  env: PopupEnv,
  defaults: GeneratorOptions,
): void {
  const options: GeneratorOptions = { ...defaults };
  container.className = 'generator';
  container.removeAttribute('role');
  container.removeAttribute('aria-label');

  let sequence = 0;
  let current = '';
  const output = el('div', 'gen-output');
  output.dir = 'ltr';
  const bar = el('div', 'strength-bar');
  bar.setAttribute('role', 'meter');
  bar.setAttribute('aria-valuemin', '0');
  bar.setAttribute('aria-valuemax', '128');
  const bitsLabel = el('span', 'gen-bits');
  const strengthRow = el('div', 'gen-strength', bar, bitsLabel);

  const regenerate = () => {
    options.length = Math.min(64, Math.max(8, Math.trunc(options.length) || 20));
    options.words = Math.min(10, Math.max(3, Math.trunc(options.words) || 4));
    const mine = ++sequence;
    env.persistGenerator({ ...options });
    void request('generate', { options: { ...options } })
      .then(result => {
        if (mine !== sequence) return;
        current = result.password;
        output.replaceChildren(tinted(result.password));
        const filled = strengthSegments(result.strengthBits);
        bar.setAttribute('aria-valuenow', String(result.strengthBits));
        bar.dataset.level = String(filled);
        bar.setAttribute('aria-label', env.t('genStrength', { bits: Math.round(result.strengthBits) }));
        bar.replaceChildren(...Array.from({ length: 5 }, (_, i) => el('span', i < filled ? 'active' : '')));
        bitsLabel.textContent = env.t('genStrength', { bits: Math.round(result.strengthBits) });
      })
      .catch(() => {
        if (mine === sequence) env.toast(env.t('error'), true);
      });
  };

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
    'gen-fields',
    length.row,
    toggleRow('gen-letters', env.t('genLetters'), options.letters, checked => {
      options.letters = checked;
      regenerate();
    }),
    toggleRow('gen-digits', env.t('genDigits'), options.digits, checked => {
      options.digits = checked;
      regenerate();
    }),
    toggleRow('gen-symbols', env.t('genSymbols'), options.symbols, checked => {
      options.symbols = checked;
      regenerate();
    }),
    toggleRow('gen-avoid', env.t('genAvoidLookAlikes'), options.avoidLookAlikes, checked => {
      options.avoidLookAlikes = checked;
      regenerate();
    }),
  );

  const words = sliderRow('gen-words', env.t('genWords'), 3, 10, options.words, value => {
    options.words = value;
    regenerate();
  });
  const separator = el('input', 'gen-separator');
  separator.id = 'gen-separator';
  separator.type = 'text';
  separator.value = options.separator;
  separator.maxLength = 8;
  separator.spellcheck = false;
  separator.addEventListener('input', () => {
    options.separator = separator.value;
    regenerate();
  });
  const separatorRow = el(
    'div',
    'gen-toggle-row',
    (() => {
      const label = el('label', '', env.t('genSeparator'));
      label.htmlFor = separator.id;
      return label;
    })(),
    separator,
  );
  const passphraseFields = el(
    'div',
    'gen-fields',
    words.row,
    separatorRow,
    toggleRow('gen-capitalise', env.t('genCapitalise'), options.capitalize, checked => {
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

  const segmented = el('div', 'gen-segmented', passwordMode, passphraseMode);
  segmented.setAttribute('role', 'group');
  segmented.setAttribute('aria-label', env.t('generator'));

  const copy = el('button', 'primary gen-copy', env.t('genCopy'));
  copy.type = 'button';
  copy.id = 'gen-copy';
  copy.addEventListener('click', async () => {
    try {
      await navigator.clipboard.writeText(current);
      env.toast(env.t('copied'));
    } catch {
      env.toast(env.t('error'), true);
    }
  });
  const fill = el('button', 'gen-fill', env.t('genFill'));
  fill.type = 'button';
  fill.id = 'gen-fill';
  fill.addEventListener('click', () => {
    void env.fillGenerated(current).catch(() => env.toast(env.t('fillError'), true));
  });
  const again = el('button', 'ghost icon-button gen-again');
  again.type = 'button';
  again.id = 'gen-regenerate';
  again.setAttribute('aria-label', env.t('genRegenerate'));
  again.title = env.t('genRegenerate');
  again.append(icon('refresh', 17));
  again.addEventListener('click', regenerate);
  const actions = el('div', 'generator-actions', copy, fill, again);

  container.replaceChildren(output, strengthRow, segmented, passwordFields, passphraseFields, actions);
  regenerate();
}
