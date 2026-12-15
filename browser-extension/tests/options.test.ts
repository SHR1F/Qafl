// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  fakeBackground,
  installChrome,
  SETTINGS,
  unlockedSession,
} from './popupHarness';

let fake: ReturnType<typeof fakeBackground>;
let createTab: ReturnType<typeof vi.fn>;

function toggle(id: string, checked: boolean): void {
  const input = document.querySelector<HTMLInputElement>(id)!;
  input.checked = checked;
  input.dispatchEvent(new Event('change', { bubbles: true }));
}

beforeAll(async () => {
  vi.resetModules();
  document.body.innerHTML = '<main id="settings"></main><aside id="feedback" hidden></aside>';
  fake = fakeBackground({
    session: () => unlockedSession(),
    settings: {
      ...structuredClone(SETTINGS),
      fieldIconOffSites: ['a.example'],
      neverSaveSites: ['b.example', 'c.example'],
    },
  });
  const installed = installChrome(fake);
  createTab = installed.createTab;
  await import('../src/options/options');
  await vi.waitFor(() => expect(document.querySelector('#field-icon')).toBeTruthy());
});

describe('options page', () => {
  it('shows every spec section', () => {
    const titles = [...document.querySelectorAll('.card-title')].map(t => t.textContent);
    expect(titles).toEqual(['General', 'Autofill', 'Saving', 'Clipboard', 'Shortcuts', 'About']);
  });

  it('round-trips every toggle through setSettings', async () => {
    expect(document.querySelector<HTMLInputElement>('#field-icon')?.checked).toBe(true);
    expect(document.querySelector<HTMLInputElement>('#open-menu-on-focus')?.checked).toBe(false);
    expect(document.querySelector<HTMLInputElement>('#offer-to-save')?.checked).toBe(true);

    toggle('#field-icon', false);
    await vi.waitFor(() =>
      expect(fake.calls('setSettings')).toContainEqual({ type: 'setSettings', patch: { fieldIcon: false } }),
    );
    await vi.waitFor(() =>
      expect(document.querySelector<HTMLInputElement>('#field-icon')?.checked).toBe(false),
    );

    toggle('#open-menu-on-focus', true);
    await vi.waitFor(() =>
      expect(fake.calls('setSettings')).toContainEqual({ type: 'setSettings', patch: { openMenuOnFocus: true } }),
    );
    await vi.waitFor(() =>
      expect(document.querySelector<HTMLInputElement>('#open-menu-on-focus')?.checked).toBe(true),
    );

    toggle('#offer-to-save', false);
    await vi.waitFor(() =>
      expect(fake.calls('setSettings')).toContainEqual({ type: 'setSettings', patch: { offerToSave: false } }),
    );
  });

  it('removes sites from both lists through setSettings', async () => {
    const removeA = [...document.querySelectorAll<HTMLButtonElement>('button')]
      .find(b => b.getAttribute('aria-label') === 'Remove a.example')!;
    removeA.click();
    await vi.waitFor(() =>
      expect(fake.calls('setSettings')).toContainEqual({ type: 'setSettings', patch: { fieldIconOffSites: [] } }),
    );
    await vi.waitFor(() => expect(document.body.textContent).toContain('No exceptions'));

    const removeB = [...document.querySelectorAll<HTMLButtonElement>('button')]
      .find(b => b.getAttribute('aria-label') === 'Remove b.example')!;
    removeB.click();
    await vi.waitFor(() =>
      expect(fake.calls('setSettings')).toContainEqual({ type: 'setSettings', patch: { neverSaveSites: ['c.example'] } }),
    );
    await vi.waitFor(() => expect(document.body.textContent).not.toContain('b.example'));
  });

  it('shows that the clipboard follows the desktop timeout', () => {
    expect(document.body.textContent).toContain('Clears with the timeout set in Qafl for desktop');
  });

  it('shows current shortcut keys and links to the browser shortcut page', async () => {
    await vi.waitFor(() => expect(document.body.textContent).toContain('Ctrl+Shift+L'));
    expect(document.body.textContent).toContain('Open the Qafl popup');
    expect(document.body.textContent).toContain('Fill the best matching login');
    expect(document.body.textContent).toContain('Not set');
    const manage = [...document.querySelectorAll<HTMLButtonElement>('button')]
      .find(b => b.textContent?.includes('Open browser shortcut settings'))!;
    manage.click();
    expect(createTab).toHaveBeenCalledWith({ url: 'chrome://extensions/shortcuts' });
  });

  it('shows extension and desktop versions, protocol, compatibility and connection', () => {
    const text = document.body.textContent ?? '';
    expect(text).toContain('1.2.0');
    expect(text).toContain('2.8.0');
    expect(text).toContain('Compatible');
    expect(text).toContain('Unlocked');
  });
});

describe('options page: language and Sign in automatically', () => {
  it('Language applies at once: العربية turns the page right-to-left and Arabic, then back', async () => {
    const select = document.querySelector<HTMLSelectElement>('#language')!;
    expect([...select.options].map(option => option.value)).toEqual(['auto', 'en', 'ar']);
    select.value = 'ar';
    select.dispatchEvent(new Event('change', { bubbles: true }));
    expect(document.documentElement.dir).toBe('rtl');
    expect(document.documentElement.lang).toBe('ar');
    await vi.waitFor(() => expect(document.querySelector('.card-title')!.textContent).toBe('عام'));
    const languageSelect = document.querySelector<HTMLSelectElement>('#language')!;
    languageSelect.value = 'en';
    languageSelect.dispatchEvent(new Event('change', { bubbles: true }));
    expect(document.documentElement.dir).toBe('ltr');
    await vi.waitFor(() => expect(document.querySelector('.card-title')!.textContent).toBe('General'));
  });

  it('shows the Sign in automatically switch with its explanation', () => {
    const input = document.querySelector<HTMLInputElement>('#auto-sign-in')!;
    expect(input.checked).toBe(true);
    expect(document.querySelector('#auto-sign-in-hint')!.textContent).toContain('never submits sign-up');
  });

  it('a bad site name is explained under the field, and the error clears as you type', async () => {
    const input = document.querySelector<HTMLInputElement>('.site-input')!;
    const add = input.parentElement!.querySelector<HTMLButtonElement>('.add-site')!;
    input.value = 'not a site';
    add.click();
    expect(input.getAttribute('aria-invalid')).toBe('true');
    const error = document.getElementById(input.getAttribute('aria-describedby')!)!;
    expect(error.hidden).toBe(false);
    expect(error.textContent).toBe('Enter a domain name like example.com.');
    input.value = 'example.com';
    input.dispatchEvent(new Event('input', { bubbles: true }));
    expect(input.hasAttribute('aria-invalid')).toBe(false);
    expect(error.hidden).toBe(true);
  });

  it('removing the last site keeps keyboard focus on the list', async () => {
    const remove = [...document.querySelectorAll<HTMLButtonElement>('button')]
      .find(b => b.getAttribute('aria-label') === 'Remove c.example');
    if (!remove) return;
    remove.focus();
    remove.click();
    await vi.waitFor(() => expect(document.body.textContent).not.toContain('c.example'));
    await vi.waitFor(() => expect(document.activeElement).not.toBe(document.body));
  });
});

