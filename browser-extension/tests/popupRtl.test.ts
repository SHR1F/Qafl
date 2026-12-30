// @vitest-environment jsdom

import { readFileSync } from 'node:fs';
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
  it('is right to left, in Arabic words, from the header to an item', () => {
    expect(document.documentElement.dir).toBe('rtl');
    expect(document.documentElement.lang).toBe('ar');
    expect(document.querySelector<HTMLInputElement>('#popup-search')?.placeholder).toBe('ابحث في كل عناصرك');
    expect(document.querySelector('#open-generator')?.getAttribute('aria-label')).toBe('إنشاء كلمة مرور');
    expect(document.querySelector('#new-item')?.getAttribute('aria-label')).toBe('بيانات دخول جديدة');
    expect(document.querySelector('#site-fill')?.textContent).toBe('املأ هذه الصفحة');
    expect(document.body.textContent).toContain('خيارات example.com');
    expect(document.body.textContent).toContain('كل العناصر');
  });

  // "482 913" must never read "913 482": every value in the detail pane is laid out left to right.
  it('keeps usernames, passwords and codes left to right', () => {
    const css = readFileSync('src/shared/ui.css', 'utf8');
    expect(css).toMatch(/\.tech\s*\{[^}]*direction:\s*ltr;[^}]*unicode-bidi:\s*isolate/);
    document.querySelector<HTMLButtonElement>('.site-card-details')!.click();
    const values = document.querySelectorAll('.detail-value');
    expect(values.length).toBeGreaterThanOrEqual(2);
    for (const value of values) expect(value.classList.contains('tech')).toBe(true);
  });

  it('moves keyboard focus to detail with ArrowLeft in RTL and back to the list with ArrowRight', () => {
    const box = document.querySelector<HTMLInputElement>('#popup-search')!;
    keydown(box, { key: 'Escape' });
    box.focus();
    keydown(box, { key: 'ArrowRight' });
    expect(document.activeElement).toBe(box);

    keydown(box, { key: 'ArrowLeft' });
    expect(document.activeElement?.classList.contains('detail-fill')).toBe(true);

    keydown(document.activeElement as HTMLElement, { key: 'ArrowRight' });
    expect(document.activeElement?.id).toBe('popup-row-0');
    // And once more to the small popup.
    keydown(document.activeElement as HTMLElement, { key: 'ArrowRight' });
    expect(document.body.dataset.layout).toBe('small');
  });
});
