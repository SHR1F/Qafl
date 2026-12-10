// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry,
  fakeBackground,
  installChrome,
  keydown,
  mountPopupDom,
  unlockedSession,
} from './popupHarness';

const alice = entry('uuid-alice', { username: 'alice@example.com' });

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  const fake = fakeBackground({
    session: () => unlockedSession(),
    home: { site: 'example.com', forSite: [alice], favorites: [entry('uuid-fav')], recent: [] },
    secrets: uuid => ({ uuid, username: 'alice@example.com', password: 'fixture-password' }),
  });
  installChrome(fake, { language: 'ar-EG' });
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('.row')).toBeTruthy());
});

describe('popup RTL mirroring', () => {
  it('renders the popup right-to-left with Arabic strings', () => {
    expect(document.documentElement.dir).toBe('rtl');
    expect(document.documentElement.lang).toBe('ar');
    expect(document.querySelector<HTMLInputElement>('#popup-search')?.placeholder).toBe('ابحث في قفل');
    expect(document.body.textContent).toContain('المفضلة');
    expect(document.querySelector('#tab-vault')?.textContent).toBe('الخزنة');
  });

  it('opens the detail with the trailing key (ArrowLeft in RTL) and slides from the left', async () => {
    const box = document.querySelector<HTMLInputElement>('#popup-search')!;
    keydown(box, { key: 'ArrowRight' });
    expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(true);

    keydown(box, { key: 'ArrowLeft' });
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(false));
    expect(document.querySelector<HTMLElement>('#popup-detail')?.classList.contains('detail-rtl')).toBe(true);

    keydown(document.activeElement as HTMLElement, { key: 'ArrowRight' });
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(true));
  });
});
