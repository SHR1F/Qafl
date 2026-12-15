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

describe('popup no-logins suggestions area and save form', () => {
  it('shows "No logins for <host>", "Save a login for this site" and the All items list below', () => {
    expect(document.querySelector('.no-logins-text')?.textContent).toBe('No logins for example.com');
    expect(document.querySelector('.save-login-link')?.textContent).toBe('Save a login for this site');
    const headings = [...document.querySelectorAll('.section-title')].map(h => h.textContent);
    expect(headings).toEqual(['All items']);
  });

  it('opens the save form in the right pane and saves through saveLogin', async () => {
    document.querySelector<HTMLButtonElement>('.save-login-link')!.click();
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
    expect(document.querySelector('#popup-toast')?.textContent).toContain('Login saved');
  });
});
