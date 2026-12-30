// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { GeneratorOptions } from '../src/shared/contract';
import { entry, fakeBackground, installChrome, mountPopupDom, unlockedSession, said } from './popupHarness';

let fake: ReturnType<typeof fakeBackground>;
let close: ReturnType<typeof vi.fn>;
let writeText: ReturnType<typeof vi.fn>;

const generated: GeneratorOptions[] = [];

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  window.location.hash = '#generator';
  fake = fakeBackground({
    session: () => unlockedSession(),
    home: { site: 'example.com', forSite: [entry('uuid-alice')], favorites: [], recent: [] },
    generate: options => {
      generated.push(structuredClone(options));
      return options.mode === 'passphrase'
        ? { password: 'Rivera-Cobalt-Harbor-Tundra', strengthBits: 64 }
        : { password: 'Ab3#xY9kLm2$pQ7wZx4vN8sD', strengthBits: 96 };
    },
  });
  const installed = installChrome(fake);
  close = installed.close;
  writeText = installed.writeText;
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(generated.length).toBeGreaterThan(0));
});

function lastOptions(): GeneratorOptions {
  return generated[generated.length - 1];
}

function setRange(id: string, value: string): void {
  const range = document.querySelector<HTMLInputElement>(id)!;
  range.value = value;
  range.dispatchEvent(new Event('input', { bubbles: true }));
}

function setNumber(id: string, value: string): void {
  const number = document.querySelector<HTMLInputElement>(id)!;
  number.value = value;
  number.dispatchEvent(new Event('change', { bubbles: true }));
}

function setToggle(id: string, checked: boolean): void {
  const toggle = document.querySelector<HTMLInputElement>(id)!;
  toggle.checked = checked;
  toggle.dispatchEvent(new Event('change', { bubbles: true }));
}

describe('popup password generator', () => {
  it('opens directly from #generator with the saved options', async () => {
    expect(document.querySelector('#open-generator')?.getAttribute('aria-pressed')).toBe('true');
    expect(document.querySelector('#popup-detail .gen-output')).toBeTruthy();
    expect(document.body.dataset.layout).toBe('small');
    expect(document.querySelectorAll('#popup-shell button.primary')).toHaveLength(1);
    expect(document.querySelector('button.primary')?.id).toBe('gen-fill');
    expect(lastOptions()).toEqual({
      mode: 'password', length: 20, letters: true, digits: true, symbols: true,
      avoidLookAlikes: true, words: 7, separator: '-', capitalize: true,
    });
    await vi.waitFor(() =>
      expect(document.querySelector('.gen-output')?.textContent).toContain('Ab3#'),
    );
  });

  it('tints digits and symbols and shows a strength meter and semantic strength word', () => {
    const output = document.querySelector('.gen-output')!;
    expect(output.querySelector('.pw-digit')?.textContent).toMatch(/[0-9]/);
    expect(output.querySelector('.pw-symbol')?.textContent).toMatch(/[^A-Za-z0-9]/);
    const meter = document.querySelector('.strength-bar')!;
    expect(meter.getAttribute('role')).toBe('meter');
    expect(meter.getAttribute('aria-valuenow')).toBe('3');
    expect(meter.querySelectorAll('span')).toHaveLength(4);
    expect(meter.querySelectorAll('span.active')).toHaveLength(3);
    expect(document.querySelector('.gen-strength-word')?.textContent).toBe('Strong, centuries to guess');
  });

  it('maps the length slider and number field to options.length, clamped', async () => {
    setRange('#gen-length-range', '32');
    await vi.waitFor(() => expect(lastOptions().length).toBe(32));
    expect(document.querySelector<HTMLInputElement>('#gen-length-number')?.value).toBe('32');

    setNumber('#gen-length-number', '12');
    await vi.waitFor(() => expect(lastOptions().length).toBe(12));
    expect(document.querySelector<HTMLInputElement>('#gen-length-range')?.value).toBe('12');

    setNumber('#gen-length-number', '500');
    await vi.waitFor(() => expect(lastOptions().length).toBe(64));
  });

  it('maps the character toggles', async () => {
    setToggle('#gen-digits', false);
    await vi.waitFor(() => expect(lastOptions().digits).toBe(false));
    setToggle('#gen-symbols', false);
    await vi.waitFor(() => expect(lastOptions().symbols).toBe(false));
    setToggle('#gen-avoid', false);
    await vi.waitFor(() => expect(lastOptions().avoidLookAlikes).toBe(false));
    setToggle('#gen-letters', false);
    await vi.waitFor(() => expect(lastOptions().letters).toBe(false));
  });

  it('maps the passphrase controls', async () => {
    document.querySelector<HTMLButtonElement>('#gen-mode-passphrase')!.click();
    await vi.waitFor(() => expect(lastOptions().mode).toBe('passphrase'));
    expect(document.querySelector('#gen-mode-passphrase')?.getAttribute('aria-pressed')).toBe('true');

    setRange('#gen-words-range', '6');
    await vi.waitFor(() => expect(lastOptions().words).toBe(6));

    const separator = document.querySelector<HTMLInputElement>('#gen-separator')!;
    separator.value = '::';
    separator.dispatchEvent(new Event('input', { bubbles: true }));
    await vi.waitFor(() => expect(lastOptions().separator).toBe('::'));

    setToggle('#gen-capitalise', false);
    await vi.waitFor(() => expect(lastOptions().capitalize).toBe(false));
    await vi.waitFor(() =>
      expect(document.querySelector('.gen-output')?.textContent).toContain('Rivera'),
    );
  });

  it('regenerates on demand and persists options through setSettings', async () => {
    const before = generated.length;
    document.querySelector<HTMLButtonElement>('#gen-regenerate')!.click();
    await vi.waitFor(() => expect(generated.length).toBeGreaterThan(before));
    await vi.waitFor(() =>
      expect(fake.calls('setSettings').some(call =>
        JSON.stringify(call).includes('"mode":"passphrase"'),
      )).toBe(true),
    );
  });

  it('copies locally with auto-clear and fills through fillGenerated, then closes', async () => {
    document.querySelector<HTMLButtonElement>('#gen-mode-password')!.click();
    await vi.waitFor(() => expect(lastOptions().mode).toBe('password'));
    await vi.waitFor(() =>
      expect(document.querySelector('.gen-output')?.textContent).toContain('Ab3#'),
    );
    document.querySelector<HTMLButtonElement>('#gen-copy')!.click();
    await vi.waitFor(() => expect(writeText).toHaveBeenCalledWith('Ab3#xY9kLm2$pQ7wZx4vN8sD'));
    await vi.waitFor(() => expect(fake.calls('armClipboardClear')).toHaveLength(1));
    expect(fake.calls('armClipboardClear')[0].hash).toMatch(/^[0-9a-f]{64}$/);
    await vi.waitFor(() =>
      expect(said()).toBe('Password copied, clears in 30 seconds'),
    );

    close.mockClear();
    document.querySelector<HTMLButtonElement>('#gen-fill')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('fillGenerated')).toContainEqual({
        type: 'fillGenerated', tabId: 7, password: 'Ab3#xY9kLm2$pQ7wZx4vN8sD',
      }),
    );
    await vi.waitFor(() => expect(close).toHaveBeenCalled());
  });
});
