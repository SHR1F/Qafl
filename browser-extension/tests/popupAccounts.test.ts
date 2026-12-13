// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry,
  fakeBackground,
  installChrome,
  mountPopupDom,
  unlockedSession,
} from './popupHarness';

const work = entry('uuid-work', { title: 'Google', username: 'shefo.work@gmail.com', url: 'https://accounts.google.com/' });
const home = entry('uuid-home', { title: 'Google', username: 'shefo.home@gmail.com', url: 'https://accounts.google.com/' });

describe('popup during a two-step sign-in for an account with no saved login', () => {
  beforeAll(async () => {
    vi.resetModules();
    mountPopupDom();
    const fake = fakeBackground({
      session: () => unlockedSession(),
      home: {
        site: 'google.com', forSite: [], otherAccounts: [work, home],
        account: { mode: 'none', identifier: 'new.person@gmail.com' }, favorites: [], recent: [],
      },
    });
    installChrome(fake);
    await import('../src/popup/popup');
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(2));
  });

  it('says there is no saved password for that account and offers to save one', () => {
    const text = document.querySelector('.no-logins-text')!.textContent;
    expect(text).toBe('No saved password for new.person@gmail.com');
    expect(document.querySelector('.save-login-link')).not.toBeNull();
  });

  it('lists the other accounts only below, under their own heading', () => {
    const headings = [...document.querySelectorAll('.section-title')].map(h => h.textContent);
    expect(headings).toEqual(['Other accounts on this site']);
    const first = document.querySelector('.home > section')!;
    expect(first.classList.contains('no-logins')).toBe(true);
  });
});
