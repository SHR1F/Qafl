// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry,
  fakeBackground,
  installChrome,
  mountPopupDom,
  unlockedSession,
} from './popupHarness';

const favourite = entry('uuid-fav', { title: 'Bank', username: 'alice@bank.test', url: 'https://bank.test/' });
let fake: ReturnType<typeof fakeBackground>;

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession(),
    home: { site: 'example.com', forSite: [], favorites: [favourite], recent: [] },
  });
  installChrome(fake);
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('.no-logins-text')).toBeTruthy());
});

describe('popup no-logins row and save form', () => {
  it('shows the slim row and saves through saveLogin', async () => {
    expect(document.querySelector('.no-logins-text')?.textContent).toBe('No logins for example.com');
    const save = document.querySelector<HTMLButtonElement>('.save-login-link')!;
    expect(save.textContent).toContain('Save a login');

    save.click();
    await vi.waitFor(() => expect(document.querySelector('#save-form')).toBeTruthy());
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
    expect(document.querySelector('#popup-toast')?.textContent).toContain('Login saved');
  });
});
