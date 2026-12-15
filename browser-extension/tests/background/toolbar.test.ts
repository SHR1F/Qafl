import { describe, expect, it } from 'vitest';
import { Toolbar, badgeText } from '../../src/background/toolbar';
import type { ToolbarLook } from '../../src/background/toolbar';
import type { SessionState } from '../../src/shared/contract';

// Before this change the toolbar button looked the same whether Qafl was
// unlocked, locked or not connected, and never said a page had logins
// (the locked and disconnected icons shipped but nothing used them).
const unlocked: SessionState = { connection: { kind: 'unlocked', databases: ['Vault'] }, protocol: 2, compatibility: 'ok' };
const locked: SessionState = { connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' };

function setup(language: 'en' | 'ar' = 'en') {
  let state = unlocked;
  const icons: ToolbarLook[] = [];
  const badges = new Map<number, string>();
  const titles = new Map<number | undefined, string>();
  const toolbar = new Toolbar({
    state: () => state,
    language: async () => language,
    setIcon: async look => { icons.push(look); },
    setBadge: async (tabId, text) => { badges.set(tabId, text); },
    setTitle: async (tabId, title) => { titles.set(tabId, title); },
  });
  return { toolbar, icons, badges, titles, setState: (next: SessionState) => { state = next; } };
}

describe('toolbar button', () => {
  it('shows how many logins the page has, as a number only', async () => {
    const { toolbar, badges, titles } = setup();
    await toolbar.loginCount(1, 'https://www.example.com/login', 2);
    await toolbar.loginCount(2, 'https://one.example/', 1);
    await toolbar.loginCount(3, 'https://none.example/', 0);
    expect([...badges]).toEqual([[1, '2'], [2, '1'], [3, '']]);
    expect(titles.get(1)).toBe('Qafl: 2 logins for example.com');
    expect(titles.get(2)).toBe('Qafl: 1 login for one.example');
    expect(titles.get(3)).toBe('Qafl Browser');
  });

  it('a count goes when the tab moves to another page, not on the same page', async () => {
    const { toolbar, badges } = setup();
    await toolbar.loginCount(1, 'https://example.com/login', 2);
    await toolbar.navigated(1, 'https://example.com/login');
    expect(badges.get(1)).toBe('2');
    await toolbar.navigated(1, 'https://news.example/');
    expect(badges.get(1)).toBe('');
  });

  it('locked: the locked icon and every count cleared; no count while locked; ready icon again on unlock', async () => {
    const { toolbar, icons, badges, titles, setState } = setup();
    await toolbar.stateChanged();
    await toolbar.loginCount(1, 'https://example.com/', 3);
    setState(locked);
    await toolbar.stateChanged();
    expect(icons).toEqual(['ready', 'locked']);
    expect(badges.get(1)).toBe('');
    expect(titles.get(1)).toBe('Qafl is locked');
    expect(titles.get(undefined)).toBe('Qafl is locked');
    await toolbar.loginCount(1, 'https://example.com/', 3);
    expect(badges.get(1)).toBe('');
    setState(unlocked);
    await toolbar.stateChanged();
    expect(icons).toEqual(['ready', 'locked', 'ready']);
  });

  it('Arabic titles, and big counts stay short', async () => {
    const { toolbar, titles } = setup('ar');
    await toolbar.loginCount(1, 'https://example.com/', 12);
    expect(titles.get(1)).toBe('قفل: 12 من بيانات الدخول لموقع example.com');
    expect(badgeText(12)).toBe('9+');
    expect(badgeText(0)).toBe('');
  });

  it('ignores stale async stateChanged and loginCount updates when state flips mid-flight', async () => {
    let state: SessionState = unlocked;
    const pendingLang: Array<(lang: 'en' | 'ar') => void> = [];
    const icons: ToolbarLook[] = [];
    const badges = new Map<number, string>();
    const toolbar = new Toolbar({
      state: () => state,
      language: () => new Promise(resolve => { pendingLang.push(resolve); }),
      setIcon: async look => { icons.push(look); },
      setBadge: async (tabId, text) => { badges.set(tabId, text); },
      setTitle: async () => {},
    });

    // Start loginCount while unlocked, then lock before language() resolves.
    const countCall = toolbar.loginCount(1, 'https://example.com/', 3);
    state = locked;
    const lockCall = toolbar.stateChanged();
    state = unlocked;
    const unlockCall = toolbar.stateChanged();

    // Resolve the slower earlier calls AFTER the latest unlock call.
    pendingLang[2]('en'); // unlockCall
    await unlockCall;
    pendingLang[1]('en'); // stale lockCall
    await lockCall;
    pendingLang[0]('en'); // stale countCall
    await countCall;

    expect(icons).toEqual(['ready']);
    expect(badges.has(1)).toBe(false);
  });
});
