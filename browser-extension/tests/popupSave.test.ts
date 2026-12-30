// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry, fakeBackground, installChrome, mountPopupDom, typeSearch, unlockedSession, said,
} from './popupHarness';

const favourite = entry('uuid-fav', { title: 'Bank', username: 'alice@bank.test', url: 'https://bank.test/' });
let fake: ReturnType<typeof fakeBackground>;
let saveLogin: () => Promise<{ saved: boolean }> = async () => ({ saved: true });

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession(),
    home: { site: 'example.com', forSite: [], favorites: [favourite], recent: [] },
    search: needle => (needle === 'bank' ? [favourite] : []),
    saveLogin: () => saveLogin(),
  });
  installChrome(fake);
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('#add-login')).toBeTruthy());
});

describe('popup: a site with nothing saved, and a new login', () => {
  it('says nothing is saved for the site, offers to add it, and lists the vault below', () => {
    expect(document.querySelector('.note-title')?.textContent).toBe('Nothing saved for example.com');
    expect(document.querySelector('.note p')?.textContent).toBe('Sign in and Qafl offers to save it.');
    expect(document.querySelector('#add-login')?.textContent).toBe('Add');
    expect([...document.querySelectorAll('.section-title')].map(h => h.textContent)).toEqual(['Favorites']);
  });

  it('opens the new login form and saves through saveLogin', async () => {
    document.querySelector<HTMLButtonElement>('#add-login')!.click();
    await vi.waitFor(() => expect(document.querySelector('#popup-detail #save-form')).toBeTruthy());
    const username = document.querySelector<HTMLInputElement>('#save-username')!;
    const password = document.querySelector<HTMLInputElement>('#save-password')!;
    expect(document.querySelector<HTMLInputElement>('#save-title')?.value).toBe('example.com');
    username.value = 'new@example.com';
    username.dispatchEvent(new Event('input', { bubbles: true }));
    password.value = 'fixture-new-password';
    password.dispatchEvent(new Event('input', { bubbles: true }));
    document.querySelector<HTMLButtonElement>('#save-submit')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('saveLogin')).toEqual([
        expect.objectContaining({
          draft: {
            site: 'example.com',
            url: 'https://example.com/sign-in',
            username: 'new@example.com',
            password: 'fixture-new-password',
          },
          title: 'example.com',
        }),
      ]),
    );
    await vi.waitFor(() => expect(document.querySelector('#save-form')).toBeNull());
    expect(said()).toBe('Saved');
    expect(document.querySelector<HTMLElement>('#island')?.dataset.says).toBe('saved');
  });

  async function openForm(password: string): Promise<void> {
    document.querySelector<HTMLButtonElement>('#new-item')!.click();
    await vi.waitFor(() => expect(document.querySelector('#save-form')).toBeTruthy());
    const input = document.querySelector<HTMLInputElement>('#save-password')!;
    input.value = password;
    input.dispatchEvent(new Event('input', { bubbles: true }));
  }

  it('says so and keeps the form when the desktop did not save the login', async () => {
    saveLogin = async () => ({ saved: false });
    await openForm('fixture-refused');
    document.querySelector<HTMLButtonElement>('#save-submit')!.click();
    await vi.waitFor(() =>
      expect(said()).toBe('Not saved. Check that the vault is open.'),
    );
    expect(document.querySelector<HTMLInputElement>('#save-password')?.value).toBe('fixture-refused');
  });

  it('saves once when Save is pressed twice', async () => {
    const before = fake.calls('saveLogin').length;
    let answer = (_: { saved: boolean }) => {};
    saveLogin = () => new Promise(resolve => { answer = resolve; });
    document.querySelector<HTMLButtonElement>('#save-submit')!.click();
    document.querySelector<HTMLButtonElement>('#save-submit')!.click();
    await vi.waitFor(() => expect(fake.calls('saveLogin').length).toBe(before + 1));
    answer({ saved: true });
    await vi.waitFor(() => expect(document.querySelector('#save-form')).toBeNull());
    expect(fake.calls('saveLogin').length).toBe(before + 1);
  });

  it('brings the form back after a lock, with what was typed and the focus in it', async () => {
    await openForm('fixture-typed-before-lock');
    document.querySelector<HTMLInputElement>('#save-password')!.focus();
    fake.dispatch(unlockedSession({ connection: { kind: 'locked' } }));
    const shell = document.querySelector<HTMLElement>('#popup-shell')!;
    await vi.waitFor(() => expect(shell.hidden).toBe(true));
    fake.dispatch(unlockedSession());
    await vi.waitFor(() => expect(shell.hidden).toBe(false));
    expect(document.querySelector<HTMLInputElement>('#save-password')?.value).toBe('fixture-typed-before-lock');
    expect(document.activeElement?.closest('#save-form')).toBeTruthy();
    document.querySelector<HTMLButtonElement>('#save-cancel')!.click();
    await vi.waitFor(() => expect(document.querySelector('#save-form')).toBeNull());
  });

  it('asks a search again after the vault unlocks', async () => {
    typeSearch('bank');
    await vi.waitFor(() => expect(fake.calls('search')).toHaveLength(1));
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(1));
    fake.dispatch(unlockedSession({ connection: { kind: 'locked' } }));
    fake.dispatch(unlockedSession());
    await vi.waitFor(() => expect(fake.calls('search')).toHaveLength(2));
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('.row')?.dataset.uuid).toBe('uuid-fav'));
    expect(document.querySelector('.no-results-text')).toBeNull();
  });
});
