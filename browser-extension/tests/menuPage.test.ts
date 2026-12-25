// @vitest-environment jsdom

import { JSDOM } from 'jsdom';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import type { AccountMatch, EntrySummary } from '../src/shared/contract';

const TOKEN = 'ab'.repeat(16);

let sent: Record<string, unknown>[];
let posted: Record<string, unknown>[];
let sessionKind: 'unlocked' | 'locked' | 'disconnected' = 'unlocked';
let entries: EntrySummary[] = [];
let menuMatch: AccountMatch | undefined;
let searchResults: EntrySummary[] = [];
let searchDelay: Promise<void> | undefined;
let totp = '123456';
type MenuWindow = Window & {
  KeyboardEvent: typeof KeyboardEvent;
  Event: typeof Event;
  HTMLElement: typeof HTMLElement;
  DOMRect: typeof DOMRect;
};
let win: MenuWindow;

function entry(partial: Partial<EntrySummary>): EntrySummary {
  return {
    uuid: 'u', title: 'Example', username: 'alice', url: 'https://example.com/login',
    group: 'Browser', database: 'Vault', hasTotp: false, hasPasskey: false,
    favorite: false, expired: false, ...partial,
  };
}

async function loadMenu(kind: string, extra = '') {
  vi.resetModules();
  const dom = new JSDOM(
    '<!doctype html><main id="menu"><div id="entries" role="listbox" tabindex="-1"></div><div id="status"></div></main>',
    { url: `chrome-extension://fixture/menu.html#token=${TOKEN}&kind=${kind}&url=${encodeURIComponent('https://example.com/login')}${extra}` },
  );
  win = dom.window as unknown as MenuWindow;
  vi.stubGlobal('window', win);
  vi.stubGlobal('document', win.document);
  vi.stubGlobal('location', win.location);
  vi.stubGlobal('navigator', win.navigator);
  vi.stubGlobal('matchMedia', () => ({
    matches: false, media: '', onchange: null,
    addEventListener: () => {}, removeEventListener: () => {},
    addListener: () => {}, removeListener: () => {}, dispatchEvent: () => true,
  }));
  vi.spyOn(win, 'postMessage').mockImplementation(((message: unknown) => {
    posted.push(message as Record<string, unknown>);
  }) as typeof win.postMessage);
  vi.spyOn(win.HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(
    () => new win.DOMRect(0, 0, 320, 200),
  );
  await import('../src/inline/menu');
  await vi.waitFor(() => expect(win.document.querySelector('#entries')!.children.length).toBeGreaterThan(0));
}

let storedLanguage: 'en' | 'ar' | undefined;

beforeEach(() => {
  storedLanguage = undefined;
  sent = [];
  posted = [];
  sessionKind = 'unlocked';
  menuMatch = undefined;
  searchResults = [];
  searchDelay = undefined;
  totp = '123456';
  entries = [entry({ uuid: 'u1' }), entry({ uuid: 'u2', title: 'Other', username: 'bob', hasTotp: true })];
  vi.stubGlobal('chrome', {
    storage: {
      sync: { get: async () => ({ settings: storedLanguage ? { language: storedLanguage } : undefined }) },
      onChanged: { addListener: () => {}, removeListener: () => {} },
    },
    runtime: {
      id: 'fixture',
      sendMessage: async (message: Record<string, unknown>) => {
        sent.push(message);
        const reply = (value: unknown) => ({ ok: true, value });
        switch (message.type) {
          case 'getSession':
            return reply({
              connection: sessionKind === 'unlocked'
                ? { kind: 'unlocked', databases: ['Vault'] } : { kind: sessionKind },
              protocol: 2, compatibility: 'ok',
            });
          case 'siteLogins': return reply(entries);
          case 'search': await searchDelay; return reply(searchResults);
          case 'menuLogins': return reply(menuMatch ?? { mode: 'open', matches: entries, others: [] });
          case 'secrets': return reply({ uuid: message.uuid, totp, totpPeriod: 30, totpRemaining: 21 });
          case 'generate': return reply({ password: 'x7#Kq9mZ2w!', strengthBits: 60 });
          case 'unlock':
            sessionKind = 'unlocked';
            return reply({ connection: { kind: 'unlocked', databases: ['Vault'] }, protocol: 2, compatibility: 'ok' });
          default: return reply(undefined);
        }
      },
    },
    action: { openPopup: async () => {} },
  });
});

function parentMessages(type: string): Record<string, unknown>[] {
  return posted.filter(m => m.type === type);
}

const doc = () => win.document;

describe('inline menu page', () => {
  it('login kind lists up to 5 logins, then the search box', async () => {
    entries = Array.from({ length: 7 }, (_, i) => entry({ uuid: 'u' + i, username: 'user' + i }));
    await loadMenu('password');
    const rows = doc().querySelectorAll('.entry-row');
    expect(rows.length).toBe(5);
    expect(rows[0].textContent).toContain('user0');
    expect(doc().querySelector<HTMLInputElement>('#menu-search')!.placeholder).toBe('Search Qafl…');
    expect(parentMessages('qafl:resize').length).toBeGreaterThan(0);
    expect(parentMessages('qafl:resize')[0].token).toBe(TOKEN);
  });

  it('selecting a login posts menu-select with the uuid and event trust', async () => {
    await loadMenu('username');
    const rows = doc().querySelectorAll<HTMLButtonElement>('.entry-row');
    rows[1].click();
    const selects = parentMessages('qafl:menu-select');
    expect(selects).toHaveLength(1);
    expect(selects[0].uuid).toBe('u2');
    expect(selects[0].token).toBe(TOKEN);
    expect(selects[0].isTrusted).toBe(false); // synthetic click in jsdom
  });

  it('in a frame from another site, a choice asks first and only the confirm button sends it', async () => {
    await loadMenu('username', '&xframe=idp.example.net&xtop=shop.example.com');
    expect(doc().querySelector('.cross-notice')!.textContent)
      .toBe('This sign-in form comes from idp.example.net, inside shop.example.com.');
    // Site names stay whole and left-to-right, so a hyphen never splits one.
    expect([...doc().querySelectorAll('.cross-notice bdi.host')].map(host => host.textContent))
      .toEqual(['idp.example.net', 'shop.example.com']);
    doc().querySelectorAll<HTMLButtonElement>('.entry-row')[0].click();
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
    const confirm = doc().querySelector<HTMLButtonElement>('.confirm-fill')!;
    expect(confirm.textContent).toBe('Fill on idp.example.net');
    doc().querySelector<HTMLButtonElement>('.confirm-cancel')!.click();
    expect(doc().querySelector('.confirm-fill')).toBeNull();
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
    doc().querySelectorAll<HTMLButtonElement>('.entry-row')[0].click();
    doc().querySelector<HTMLButtonElement>('.confirm-fill')!.click();
    const selects = parentMessages('qafl:menu-select');
    expect(selects).toHaveLength(1);
    expect(selects[0]).toMatchObject({ uuid: 'u1', confirmed: true });
  });

  it('a same-site menu sends a choice at once, unconfirmed', async () => {
    await loadMenu('username');
    expect(doc().querySelector('.cross-notice')).toBeNull();
    doc().querySelectorAll<HTMLButtonElement>('.entry-row')[0].click();
    expect(parentMessages('qafl:menu-select')[0]).toMatchObject({ uuid: 'u1', confirmed: false });
  });

  it('newPassword kind puts Use a strong password first with a preview, logins after', async () => {
    await loadMenu('newPassword');
    const generated = doc().querySelector('.generated-row')!;
    expect(generated).toBeTruthy();
    expect(generated.textContent).toContain('Use a strong password');
    expect(generated.querySelector('.password-preview')!.textContent).toContain('…');
    const container = doc().querySelector('#entries')!;
    expect(container.firstElementChild).toBe(generated);
    expect(doc().querySelectorAll('.entry-row').length).toBe(2);
    expect(sent.some(m => m.type === 'generate')).toBe(true);
  });

  it('otp kind shows the large code with ring and Fill code selects the item', async () => {
    await loadMenu('otp');
    const code = doc().querySelector('.otp-code')!;
    expect(code.textContent).toContain('123 456');
    expect(doc().querySelector('.otp-ring')).toBeTruthy();
    expect(sent).toContainEqual(expect.objectContaining({ type: 'secrets', uuid: 'u2' }));
    doc().querySelector<HTMLButtonElement>('.fill-code')!.click();
    const selects = parentMessages('qafl:menu-select');
    expect(selects).toHaveLength(1);
    expect(selects[0].uuid).toBe('u2');
  });

  it('a Steam code keeps its letters', async () => {
    totp = 'R7K2D';
    await loadMenu('otp');
    expect(doc().querySelector('.otp-code')!.textContent).toBe('R7K 2D');
  });

  it('with codes for several accounts, says whose code is shown and offers the others', async () => {
    entries = [
      entry({ uuid: 'u1', username: 'alice', hasTotp: true }),
      entry({ uuid: 'u2', username: 'bob', hasTotp: true }),
      entry({ uuid: 'u3', username: 'carol' }),
    ];
    await loadMenu('otp');
    await vi.waitFor(() => expect(doc().querySelector('.account-for')).not.toBeNull());
    expect(doc().querySelector('.account-for')!.textContent).toBe('alice');
    const rows = [...doc().querySelectorAll<HTMLButtonElement>('.entry-row')];
    expect(rows.map(row => row.dataset.uuid)).toEqual(['u2']);
    rows[0].click();
    expect(parentMessages('qafl:menu-select')[0]).toMatchObject({ uuid: 'u2' });
  });

  it('locked kind shows one unlock row, unlocks and refreshes in place', async () => {
    sessionKind = 'locked';
    await loadMenu('password');
    const row = doc().querySelector('.locked-row')!;
    expect(row.textContent).toBe('Unlock Qafl to fill');
    expect(doc().querySelectorAll('.entry-row').length).toBe(0);
    (row as HTMLButtonElement).click();
    await vi.waitFor(() => expect(doc().querySelectorAll('.entry-row').length).toBe(2));
    expect(sent.some(m => m.type === 'unlock')).toBe(true);
    // Two logins and no account to go by: the person picks.
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
  });

  it('after unlocking, the one login that fits is filled without asking again', async () => {
    sessionKind = 'locked';
    entries = [entry({ uuid: 'u1' })];
    await loadMenu('password');
    doc().querySelector<HTMLButtonElement>('.locked-row')!.click();
    await vi.waitFor(() => expect(parentMessages('qafl:menu-select')).toHaveLength(1));
    expect(parentMessages('qafl:menu-select')[0]).toMatchObject({ uuid: 'u1', confirmed: false });
  });

  it('after unlocking, the signing-in account\'s login is filled even with other accounts saved', async () => {
    sessionKind = 'locked';
    const [alice, bob] = entries;
    menuMatch = { mode: 'exact', basis: 'typed', identifier: 'bob', matches: [bob], others: [alice] };
    await loadMenu('password');
    doc().querySelector<HTMLButtonElement>('.locked-row')!.click();
    await vi.waitFor(() => expect(parentMessages('qafl:menu-select')).toHaveLength(1));
    expect(parentMessages('qafl:menu-select')[0].uuid).toBe('u2');
  });

  it('a menu that opens already unlocked never fills by itself', async () => {
    entries = [entry({ uuid: 'u1' })];
    await loadMenu('password');
    await new Promise(resolve => setTimeout(resolve, 20));
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
  });

  it('keyboard: arrows move selection and Enter activates it', async () => {
    await loadMenu('password');
    const key = (k: string) => doc().dispatchEvent(new win.KeyboardEvent('keydown', { key: k, bubbles: true, cancelable: true }));
    key('ArrowUp'); // wraps to last (search row)
    let active = doc().querySelectorAll<HTMLElement>('#entries [data-active="true"]');
    expect(active).toHaveLength(1);
    key('ArrowDown'); // wraps to first login row
    active = doc().querySelectorAll<HTMLElement>('#entries [data-active="true"]');
    expect(active).toHaveLength(1);
    expect(active[0].textContent).toContain('alice');
    key('Enter');
    const selects = parentMessages('qafl:menu-select');
    expect(selects.length).toBeGreaterThan(0);
    expect(selects[0].uuid).toBe('u1');
  });

  it('Esc posts menu-close to the parent', async () => {
    await loadMenu('password');
    doc().dispatchEvent(new win.KeyboardEvent('keydown', { key: 'Escape', cancelable: true }));
    expect(parentMessages('qafl:menu-close')).toHaveLength(1);
  });

  it('Settings → Language العربية renders RTL with Arabic strings', async () => {
    storedLanguage = 'ar';
    await loadMenu('password');
    expect(doc().documentElement.dir).toBe('rtl');
    expect(doc().documentElement.lang).toBe('ar');
    expect(doc().querySelector<HTMLInputElement>('#menu-search')!.placeholder).toBe('بحث في قفل…');
  });
});

describe('inline menu: the account being signed in to', () => {
  it('one exact match shows only that login, named, with Other accounts folded', async () => {
    const [alice, bob] = entries;
    menuMatch = { mode: 'exact', basis: 'typed', identifier: 'bob', matches: [bob], others: [alice] };
    await loadMenu('password');
    const rows = () => [...doc().querySelectorAll('.entry-row')].map(row => row.textContent);
    expect(rows()).toHaveLength(1);
    expect(rows()[0]).toContain('bob');
    expect(doc().querySelector('.account-for')!.textContent).toBe('Signing in as bob');
    const others = doc().querySelector<HTMLButtonElement>('.others-row')!;
    expect(others.textContent).toContain('Other accounts');
    // Step two: the matching login is already chosen, so ↓ then Enter fills it.
    expect(doc().querySelector('#entries [data-active="true"]')!.textContent).toContain('bob');
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
    others.click();
    expect(rows()).toHaveLength(2);
    expect(rows()[1]).toContain('alice');
    expect(doc().querySelector('.others-row')).toBeNull();
  });

  it('no account known: the site label, the login last used here first and tagged', async () => {
    const [alice, bob] = entries;
    menuMatch = { mode: 'open', lastUsed: bob.uuid, matches: [bob, alice], others: [] };
    await loadMenu('password');
    expect(doc().querySelector('.section-label')!.textContent).toBe('For example.com');
    const rows = [...doc().querySelectorAll<HTMLElement>('.entry-row')];
    expect(rows[0].dataset.uuid).toBe(bob.uuid);
    expect(rows[0].querySelector('.last-used-tag')!.textContent).toBe('Last used here');
    expect(rows[1].querySelector('.last-used-tag')).toBeNull();
    // Nothing is chosen until the person moves or clicks.
    expect(doc().querySelector('#entries [data-active="true"]')).toBeNull();
  });

  it('the footer opens Qafl, and offers Generate password on a new-password field', async () => {
    const openPopup = vi.fn(async () => {});
    (globalThis as unknown as { chrome: { action: { openPopup: unknown } } }).chrome.action.openPopup = openPopup;
    await loadMenu('password');
    const footer = () => [...doc().querySelectorAll<HTMLButtonElement>('.menu-footer .footer-action')]
      .map(button => button.textContent);
    expect(footer()).toEqual(['Open Qafl', 'Search all logins']);
    doc().querySelector<HTMLButtonElement>('.menu-footer .footer-action')!.click();
    await vi.waitFor(() => expect(openPopup).toHaveBeenCalled());
    await vi.waitFor(() => expect(parentMessages('qafl:menu-close')).toHaveLength(1));
    await loadMenu('newPassword');
    expect(footer()).toEqual(['Open Qafl', 'Generate password']);
  });

  it('no saved login for the account: says so, lists no login, never fills', async () => {
    menuMatch = { mode: 'none', basis: 'typed', identifier: 'name@example.com', matches: [], others: entries };
    await loadMenu('password');
    expect(doc().querySelector('.account-none')!.textContent).toBe('No saved password for name@example.com');
    expect(doc().querySelectorAll('.entry-row')).toHaveLength(0);
    expect(doc().querySelector('#menu-search')).not.toBeNull();
    expect(doc().body.textContent).toContain('Qafl will offer to save it');
    const key = (k: string) => doc().dispatchEvent(new win.KeyboardEvent('keydown', { key: k, bubbles: true, cancelable: true }));
    key('ArrowDown');
    key('Enter');
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
  });

  it('one-time codes come only from the matching account', async () => {
    const [alice, bob] = entries;
    menuMatch = { mode: 'exact', basis: 'page', identifier: 'alice', matches: [alice], others: [bob] };
    await loadMenu('otp');
    expect(doc().body.textContent).toContain('No one-time code for this site');
    expect(sent.some(m => m.type === 'secrets')).toBe(false);
  });

  it('Arabic: the account names stay whole inside Arabic text', async () => {
    menuMatch = { mode: 'none', basis: 'page', identifier: 'name@example.com', matches: [], others: entries };
    storedLanguage = 'ar';
    await loadMenu('password');
    const line = doc().querySelector('.account-none')!;
    expect(line.textContent).toBe('لا توجد كلمة مرور محفوظة لـ name@example.com');
    expect(line.querySelector('bdi')!.textContent).toBe('name@example.com');
  });
});

describe('inline menu: searching the whole vault', () => {
  const elsewhere = entry({ uuid: 'far', title: 'Work mail', username: 'carol', url: 'https://mail.example.org/' });
  const key = (target: EventTarget, k: string) =>
    target.dispatchEvent(new win.KeyboardEvent('keydown', { key: k, bubbles: true, cancelable: true }));

  async function search(text: string) {
    const input = doc().querySelector<HTMLInputElement>('#menu-search')!;
    input.value = text;
    input.dispatchEvent(new win.Event('input', { bubbles: true }));
    await vi.waitFor(() => expect(doc().querySelector('.search-results')!.children.length).toBeGreaterThan(0));
    return input;
  }

  it('a match for this site fills at once; one for another site asks first, naming both sites', async () => {
    searchResults = [elsewhere];
    await loadMenu('password');
    await search('bob');
    // The site's own login comes from the menu's list even before the vault answers.
    const rows = () => [...doc().querySelectorAll<HTMLButtonElement>('.result-row')];
    expect(rows().map(row => row.dataset.uuid)).toEqual(['u2', 'far']);
    expect(rows()[1].textContent).toContain('Other site');
    expect(sent).toContainEqual(expect.objectContaining({ type: 'search', query: 'bob' }));

    rows()[1].click();
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
    const question = doc().querySelector('.other-site-question')!;
    expect(question.textContent).toBe('This login is saved for mail.example.org. Fill it on example.com?');
    expect([...question.querySelectorAll('bdi.host')].map(host => host.textContent)).toEqual(['mail.example.org', 'example.com']);
    doc().querySelector<HTMLButtonElement>('.other-site-confirm .confirm-fill')!.click();
    expect(parentMessages('qafl:menu-select')).toEqual([
      expect.objectContaining({ uuid: 'far', confirmed: true, otherSite: true }),
    ]);

    rows()[0].click();
    expect(parentMessages('qafl:menu-select')[1]).toMatchObject({ uuid: 'u2', confirmed: false });
    expect(parentMessages('qafl:menu-select')[1].otherSite).toBeUndefined();
  });

  it('Esc clears the search before it closes the menu; nothing found says so', async () => {
    await loadMenu('password');
    const input = await search('zzz');
    expect(doc().querySelector('.no-results')!.textContent).toBe('Nothing found');
    key(input, 'Escape');
    expect(input.value).toBe('');
    expect(doc().querySelectorAll('.result-row')).toHaveLength(0);
    expect(parentMessages('qafl:menu-close')).toHaveLength(0);
    key(input, 'Escape');
    expect(parentMessages('qafl:menu-close')).toHaveLength(1);
  });

  it('Enter in the box takes the first result', async () => {
    await loadMenu('password');
    const input = await search('alice');
    key(input, 'Enter');
    expect(parentMessages('qafl:menu-select')[0]).toMatchObject({ uuid: 'u1' });
  });

  it('Enter pressed before the new results arrive takes the new first result, not the old one', async () => {
    await loadMenu('password');
    const input = await search('alice');
    let answer = () => {};
    searchDelay = new Promise(resolve => { answer = resolve; });
    input.value = 'bob';
    input.dispatchEvent(new win.Event('input', { bubbles: true }));
    key(input, 'Enter');
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
    answer();
    await vi.waitFor(() => expect(parentMessages('qafl:menu-select')).toHaveLength(1));
    expect(parentMessages('qafl:menu-select')[0]).toMatchObject({ uuid: 'u2' });
  });

  it('Enter in the box takes a login row the person arrowed to, not the first result', async () => {
    searchResults = [entry({ uuid: 'u1' })];
    await loadMenu('password');
    const input = await search('alice');
    // The rows are u1, u2, the search box, then the results: arrow onto u2.
    key(input, 'ArrowDown');
    key(input, 'ArrowDown');
    expect((doc().querySelector('.entry-row[data-active="true"]') as HTMLElement | null)?.dataset.uuid).toBe('u2');
    key(input, 'Enter');
    expect(parentMessages('qafl:menu-select')[0]).toMatchObject({ uuid: 'u2' });
  });

  it('inside a frame from another site, logins saved for other sites are not offered', async () => {
    searchResults = [elsewhere];
    await loadMenu('password', '&xframe=idp.example.net&xtop=shop.example.com');
    await search('carol');
    expect(doc().querySelectorAll('.result-row')).toHaveLength(0);
    expect(doc().querySelector('.no-results')).not.toBeNull();
  });

  it('Arabic: the question keeps both site names whole', async () => {
    storedLanguage = 'ar';
    searchResults = [elsewhere];
    await loadMenu('password');
    await search('carol');
    doc().querySelector<HTMLButtonElement>('.result-row')!.click();
    expect(doc().querySelector('.other-site-question')!.textContent)
      .toBe('بيانات الدخول هذه محفوظة لـ mail.example.org. هل تملؤها في example.com؟');
    expect(doc().querySelector('.confirm-fill')!.textContent).toBe('تعبئة هنا');
  });
});
