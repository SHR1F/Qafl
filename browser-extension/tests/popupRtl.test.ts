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

const alice = entry('uuid-alice', { title: 'Example', username: 'alice@example.com' });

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
  it('renders the popup right-to-left with Arabic strings across header, list and detail', () => {
    expect(document.documentElement.dir).toBe('rtl');
    expect(document.documentElement.lang).toBe('ar');
    expect(document.querySelector<HTMLInputElement>('#popup-search')?.placeholder).toBe('ابحث في قفل');
    expect(document.querySelector('#open-generator')?.getAttribute('aria-label')).toBe('مولّد كلمات المرور');
    expect(document.querySelector('#new-item')?.getAttribute('aria-label')).toBe('عنصر جديد');
    expect(document.body.textContent).toContain('اقتراحات لـ example.com');
    expect(document.body.textContent).toContain('كل العناصر');
    expect(document.querySelector('.detail-fill')?.textContent).toBe('تعبئة تلقائية');
  });

  it('moves keyboard focus to detail with ArrowLeft in RTL and back to the list with ArrowRight', () => {
    const box = document.querySelector<HTMLInputElement>('#popup-search')!;
    box.focus();
    keydown(box, { key: 'ArrowRight' });
    expect(document.activeElement).toBe(box);

    keydown(box, { key: 'ArrowLeft' });
    expect(document.activeElement?.classList.contains('detail-fill')).toBe(true);

    keydown(document.activeElement as HTMLElement, { key: 'ArrowRight' });
    expect(document.activeElement?.id).toBe('popup-row-0');
  });
});
