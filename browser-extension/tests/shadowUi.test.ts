// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { defaults } from '../src/shared/messages';
import type { ViewState } from '../src/shared/messages';
import { ShadowUi } from '../src/content/shadowUi';

const view: ViewState = { connection: 'connected', vaultName: '', id: '', settings: defaults };
const callbacks = {
  open: vi.fn(),
  unlock: vi.fn(),
  fill: vi.fn(async () => true),
  generated: vi.fn(() => true),
  registerMenu: vi.fn(async () => {}),
  dismissMenu: vi.fn(),
  save: vi.fn(async () => {}),
  dismiss: vi.fn(async () => {}),
};

beforeEach(() => {
  vi.clearAllMocks();
  vi.stubGlobal('CSSStyleSheet', class {
    replaceSync() {}
    set adoptedStyleSheets(_sheets: CSSStyleSheet[]) {}
  });
  vi.stubGlobal('matchMedia', () => ({
    matches: false, media: '', onchange: null,
    addEventListener: () => {}, removeEventListener: () => {},
    addListener: () => {}, removeListener: () => {}, dispatchEvent: () => true,
  }));
  vi.stubGlobal('chrome', {
    runtime: { getURL: (path: string) => 'chrome-extension://fixture/' + path, id: 'fixture' },
  });
  document.body.innerHTML = '<input type="password" autocomplete="current-password">';
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number((this as HTMLElement).dataset.w ?? 240), Number((this as HTMLElement).dataset.h ?? 32));
  });
  Object.defineProperty(window, 'innerWidth', { value: 1024, configurable: true });
  Object.defineProperty(window, 'innerHeight', { value: 768, configurable: true });
});

describe('badge behaviour', () => {
  it('badge click only opens the menu and never fills', async () => {
    const ui = new ShadowUi(view, callbacks);
    const host = document.documentElement.lastElementChild as HTMLElement;
    const shadow = (ui as unknown as { shadow: ShadowRoot }).shadow;
    const badge = shadow.querySelector('.badge') as HTMLButtonElement;
    expect(host).toBeTruthy();
    expect(badge).toBeTruthy();
    badge.dispatchEvent(new MouseEvent('click', { bubbles: true }));
    // Synthetic (untrusted) clicks are ignored; a trusted click only opens.
    expect(callbacks.open).not.toHaveBeenCalled();
    expect(callbacks.fill).not.toHaveBeenCalled();
    void ui;
  });

  it('openMenu registers a token and embeds the extension menu page', async () => {
    const ui = new ShadowUi(view, callbacks);
    const field = document.querySelector<HTMLInputElement>('input')!;
    expect(await ui.openMenu(field, 'password')).toBe(true);
    expect(callbacks.registerMenu).toHaveBeenCalledTimes(1);
    const token = (callbacks.registerMenu.mock.calls[0] as unknown[])[0] as string;
    expect(token).toMatch(/^[0-9a-f]{32}$/);
    const iframe = (ui as unknown as { shadow: ShadowRoot }).shadow.querySelector('iframe');
    expect(iframe?.getAttribute('src')).toContain('menu.html#token=' + token);
    expect(ui.isOpen).toBe(true);
    ui.close();
    expect(callbacks.dismissMenu).toHaveBeenCalledWith(token);
  });
});
