// @vitest-environment jsdom

import { otherLayout } from '../src/shared/keyboardLayout';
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

let passkeys = 0;
let lookAlike: { uuid: string; title: string; site: string } | null = null;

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
let storedSettings: Record<string, unknown> | undefined;
let staysLocked = false;

beforeEach(() => {
  storedLanguage = undefined;
  storedSettings = undefined;
  staysLocked = false;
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
      sync: { get: async () => ({ settings: { ...storedSettings, ...(storedLanguage ? { language: storedLanguage } : {}) } }) },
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
          case 'getSettings': return reply({ fieldIconOffSites: ['old.example'] });
          case 'lookAlike': return reply(lookAlike);
          case 'menuPasskeys': return reply({ count: passkeys });
          case 'unlock':
            if (staysLocked) return reply({ connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' });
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
  const footer = () => [...doc().querySelectorAll<HTMLButtonElement>('.menu-footer button')];
  const footerButton = (label: string) => footer().find(button => button.textContent === label)!;

  it('login kind lists up to 5 logins; the first leads, and two quiet actions wait below', async () => {
    entries = Array.from({ length: 7 }, (_, i) => entry({ uuid: 'u' + i, username: 'user' + i }));
    await loadMenu('password');
    const rows = doc().querySelectorAll('.entry-row');
    expect(rows.length).toBe(5);
    expect(rows[0].textContent).toContain('user0');
    expect((rows[0] as HTMLElement).dataset.lead).toBe('true');
    expect((rows[1] as HTMLElement).dataset.lead).toBe('false');
    expect(footer().map(button => button.textContent)).toEqual(['Search', 'New password']);
    expect(doc().querySelector('#menu-search')).toBeNull();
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
      .toBe('This form comes from idp.example.netIt sits inside shop.example.com. Qafl fills it for the form’s own site.');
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

  it('newPassword kind puts a strong password first, whole, and says it is kept; logins after', async () => {
    await loadMenu('newPassword');
    const generated = doc().querySelector('.generated-row')!;
    expect(generated).toBeTruthy();
    expect(generated.textContent).toContain('Strong, made for this site');
    expect(generated.querySelector('.password-preview')!.textContent).toBe('x7#Kq9mZ2w!');
    expect(doc().querySelector('.kept-line')!.textContent).toContain('Saved as you use it');
    const container = doc().querySelector('#entries')!;
    expect(container.firstElementChild).toBe(generated);
    expect(doc().querySelectorAll('.entry-row').length).toBe(2);
    expect(sent.some(m => m.type === 'generate')).toBe(true);
  });

  it('a form that changes a password does not claim the new one is kept at once', async () => {
    await loadMenu('newPassword', '&change=1');
    await vi.waitFor(() => expect(doc().querySelector('.kept-line')).not.toBeNull());
    expect(doc().querySelector('.kept-line')!.textContent).toContain('offers to update the saved login');
  });

  it('where Qafl may not save, nothing says it will', async () => {
    storedSettings = { neverSaveSites: ['example.com'] };
    await loadMenu('newPassword');
    await vi.waitFor(() => expect(doc().querySelector('.generated-row')).not.toBeNull());
    expect(doc().querySelector('.kept-line')).toBeNull();
    storedSettings = { offerToSave: false };
    entries = [];
    await loadMenu('password');
    expect(doc().querySelector('.nothing-saved')!.textContent).not.toContain('offers to save');
  });

  it('otp kind: the code is the button, with its time under it', async () => {
    await loadMenu('otp');
    const code = doc().querySelector('.otp-code')!;
    expect(code.textContent).toContain('123 456');
    expect((code as HTMLElement).dir).toBe('ltr');
    expect(doc().querySelector<HTMLElement>('.time-bar > i')!.style.width).toMatch(/^\d/);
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
    expect(row.textContent).toContain('Your vault is locked');
    expect(row.querySelector('.live-mark')!.getAttribute('data-state')).toBe('locked');
    expect(doc().querySelectorAll('.entry-row').length).toBe(0);
    row.querySelector('button')!.click();
    expect(row.textContent).toContain('Waiting for the Qafl app');
    await vi.waitFor(() => expect(doc().querySelectorAll('.entry-row').length).toBe(2));
    expect(sent.some(m => m.type === 'unlock')).toBe(true);
    // Two logins and no account to go by: the person picks.
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
  });

  it('after unlocking, the one login that fits is filled without asking again', async () => {
    sessionKind = 'locked';
    entries = [entry({ uuid: 'u1' })];
    await loadMenu('password');
    doc().querySelector<HTMLButtonElement>('.locked-row button')!.click();
    await vi.waitFor(() => expect(parentMessages('qafl:menu-select')).toHaveLength(1));
    expect(parentMessages('qafl:menu-select')[0]).toMatchObject({ uuid: 'u1', confirmed: false });
  });

  it('after unlocking, the signing-in account\'s login is filled even with other accounts saved', async () => {
    sessionKind = 'locked';
    const [alice, bob] = entries;
    menuMatch = { mode: 'exact', basis: 'typed', identifier: 'bob', matches: [bob], others: [alice] };
    await loadMenu('password');
    doc().querySelector<HTMLButtonElement>('.locked-row button')!.click();
    await vi.waitFor(() => expect(parentMessages('qafl:menu-select')).toHaveLength(1));
    expect(parentMessages('qafl:menu-select')[0].uuid).toBe('u2');
  });

  it('still locked after asking: says so and offers it again', async () => {
    sessionKind = 'locked';
    staysLocked = true;
    await loadMenu('password');
    doc().querySelector<HTMLButtonElement>('.locked-row button')!.click();
    await vi.waitFor(() => expect(doc().querySelector('#status')!.textContent).toBe('The vault is still locked.'));
    expect(doc().querySelector('.locked-row')!.textContent).toContain('Your vault is locked');
    expect(doc().querySelector<HTMLElement>('.locked-row .state-actions')!.hidden).toBe(false);
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
  });

  it('Qafl not running, or not answering: one sentence and Try again', async () => {
    sessionKind = 'disconnected';
    await loadMenu('password');
    expect(doc().querySelector('.not-running')!.textContent).toContain('Qafl is not running');
    sessionKind = 'unlocked';
    doc().querySelector<HTMLButtonElement>('.not-running button')!.click();
    await vi.waitFor(() => expect(doc().querySelectorAll('.entry-row')).toHaveLength(2));
  });

  it('nothing saved: names the site, and can put the Qafl button away on this site', async () => {
    entries = [];
    await loadMenu('username');
    const none = doc().querySelector('.nothing-saved')!;
    expect(none.textContent).toContain('Nothing saved for example.com');
    expect([...none.querySelectorAll('button')].map(button => button.textContent)).toEqual(['Search the vault', 'Not on this site']);
    none.querySelectorAll('button')[1].click();
    await vi.waitFor(() => expect(doc().querySelector('.off-here')).not.toBeNull());
    expect(sent).toContainEqual(expect.objectContaining({ type: 'setSettings', patch: { fieldIconOffSites: ['old.example', 'example.com'] } }));
    expect(doc().querySelector('.off-here')!.textContent).toContain('off on example.com');
  });

  it('a menu that opens already unlocked never fills by itself, not even with Enter', async () => {
    entries = [entry({ uuid: 'u1' })];
    await loadMenu('password');
    await new Promise(resolve => setTimeout(resolve, 20));
    // The row only leads: until ↓ or a click chose it, Enter does nothing.
    doc().dispatchEvent(new win.KeyboardEvent('keydown', { key: 'Enter', bubbles: true, cancelable: true }));
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
  });

  it('keyboard: arrows move selection and Enter activates it', async () => {
    await loadMenu('password');
    const key = (k: string) => doc().dispatchEvent(new win.KeyboardEvent('keydown', { key: k, bubbles: true, cancelable: true }));
    key('ArrowUp'); // wraps to the last action under the rows
    let active = doc().querySelectorAll<HTMLElement>('#menu [data-active="true"]');
    expect(active).toHaveLength(1);
    expect(active[0].textContent).toBe('New password');
    key('ArrowDown'); // wraps to first login row
    active = doc().querySelectorAll<HTMLElement>('#menu [data-active="true"]');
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
    expect(footer().map(button => button.textContent)).toEqual(['بحث', 'كلمة جديدة']);
    footerButton('بحث').click();
    expect(doc().querySelector<HTMLInputElement>('#menu-search')!.placeholder).toBe('الاسم أو المستخدم أو الموقع');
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
    expect(others.textContent).toBe('Another account (1)');
    // Step two: the matching login is already chosen, so ↓ then Enter fills it.
    expect(doc().querySelector('#entries [data-active="true"]')!.textContent).toContain('bob');
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
    others.click();
    expect(rows()).toHaveLength(2);
    expect(rows()[1]).toContain('alice');
    expect(doc().querySelector('.others-row')).toBeNull();
  });

  it('no account known: the login last used here comes first and says so', async () => {
    const [alice, bob] = entries;
    menuMatch = { mode: 'open', lastUsed: bob.uuid, matches: [bob, alice], others: [] };
    await loadMenu('password');
    const rows = [...doc().querySelectorAll<HTMLElement>('.entry-row')];
    expect(rows[0].dataset.uuid).toBe(bob.uuid);
    expect(rows[0].querySelector('.last-used-tag')!.textContent).toBe(' · Last used here');
    // The account keeps its own dots when it is long; the note never shows by half.
    expect(rows[0].querySelector('.caption-main')!.textContent).toBe(bob.username);
    expect(rows[1].querySelector('.last-used-tag')).toBeNull();
    // A name is cut in its own direction, so a long English one keeps its beginning in Arabic too.
    expect(rows[0].querySelector('strong')!.dir).toBe('auto');
    // Nothing is chosen until the person moves or clicks.
    expect(doc().querySelector('#entries [data-active="true"]')).toBeNull();
  });

  it('the actions under the rows: Search and Open Qafl, or Search and New password on a password field', async () => {
    const openPopup = vi.fn(async () => {});
    (globalThis as unknown as { chrome: { action: { openPopup: unknown } } }).chrome.action.openPopup = openPopup;
    await loadMenu('username');
    const footer = () => [...doc().querySelectorAll<HTMLButtonElement>('.menu-footer .footer-action')];
    expect(footer().map(button => button.textContent)).toEqual(['Search', 'Open Qafl']);
    footer()[1].click();
    await vi.waitFor(() => expect(openPopup).toHaveBeenCalled());
    await vi.waitFor(() => expect(parentMessages('qafl:menu-close')).toHaveLength(1));
    await loadMenu('password');
    footer()[1].click();
    await vi.waitFor(() => expect(doc().querySelector('.generated-row')).not.toBeNull());
    expect(doc().querySelectorAll('.entry-row')).toHaveLength(0);
    doc().querySelector<HTMLButtonElement>('.generated-main')!.click();
    expect(parentMessages('qafl:menu-generated')[0]).toMatchObject({ password: 'x7#Kq9mZ2w!', isTrusted: false });
    footer()[0].click(); // Back
    await vi.waitFor(() => expect(doc().querySelectorAll('.entry-row')).toHaveLength(2));
  });

  it('no saved login for the account: says so, lists no login, never fills', async () => {
    menuMatch = { mode: 'none', basis: 'typed', identifier: 'name@example.com', matches: [], others: entries };
    await loadMenu('password');
    expect(doc().querySelector('.account-none')!.textContent).toBe('No saved password for name@example.com');
    expect(doc().querySelectorAll('.entry-row')).toHaveLength(0);
    expect(doc().body.textContent).toContain('Qafl offers to save it');
    const key = (k: string) => doc().dispatchEvent(new win.KeyboardEvent('keydown', { key: k, bubbles: true, cancelable: true }));
    key('Enter');
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
    // The other accounts are one action away, never listed first.
    doc().querySelector<HTMLButtonElement>('.others-row')!.click();
    expect(doc().querySelectorAll('.entry-row')).toHaveLength(2);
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
    // Typing a letter anywhere in the menu opens the search box.
    if (!doc().querySelector('#menu-search')) key(doc(), text[0]!);
    const input = doc().querySelector<HTMLInputElement>('#menu-search')!;
    input.value = text;
    input.dispatchEvent(new win.Event('input', { bubbles: true }));
    await vi.waitFor(() => expect(sent).toContainEqual(expect.objectContaining({ type: 'search', query: text })));
    await new Promise(resolve => setTimeout(resolve, 5));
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
    expect(question.textContent).toBe('This login belongs to mail.example.org');
    const panel = doc().querySelector('.other-site-confirm')!;
    expect([...panel.querySelectorAll('bdi.host')].map(host => host.textContent)).toEqual(['mail.example.org', 'example.com']);
    // The safe way out holds the keyboard; filling here is the quiet one.
    expect(doc().activeElement).toBe(panel.querySelector('.confirm-cancel'));
    expect(panel.querySelector('.primary')).toBeNull();
    doc().querySelector<HTMLButtonElement>('.other-site-confirm .confirm-fill')!.click();
    expect(parentMessages('qafl:menu-select')).toEqual([
      expect.objectContaining({ uuid: 'far', confirmed: true, otherSite: true }),
    ]);

    doc().querySelector<HTMLButtonElement>('.confirm-cancel')!.click();
    expect(doc().querySelector('.other-site-confirm')).toBeNull();
    rows()[0].click();
    expect(parentMessages('qafl:menu-select')[1]).toMatchObject({ uuid: 'u2', confirmed: false });
    expect(parentMessages('qafl:menu-select')[1].otherSite).toBeUndefined();
  });

  it('Esc clears the search before it closes the menu; nothing found says so', async () => {
    await loadMenu('password');
    const input = await search('zzz');
    expect(doc().querySelector('.no-results')!.textContent).toContain('Nothing found');
    key(input, 'Escape');
    expect(input.value).toBe('');
    // An empty box shows this site's own logins again.
    expect(doc().querySelectorAll('.result-row')).toHaveLength(2);
    key(input, 'Enter');
    expect(parentMessages('qafl:menu-select')).toHaveLength(0);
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

  it('Enter in the box takes the row the person arrowed to, not the first result', async () => {
    searchResults = [entry({ uuid: 'u1' }), entry({ uuid: 'u2', title: 'Other', username: 'bob' })];
    await loadMenu('password');
    const input = await search('example');
    key(input, 'ArrowDown');
    key(input, 'ArrowDown');
    expect((doc().querySelector('.entry-row[data-active="true"]') as HTMLElement | null)?.dataset.uuid).toBe('u2');
    key(input, 'Enter');
    expect(parentMessages('qafl:menu-select')[0]).toMatchObject({ uuid: 'u2' });
  });

  it('finds what was typed with the other keyboard layout on, and says so', async () => {
    await loadMenu('password');
    const name = (doc().querySelector('.entry-row strong')!.textContent ?? '').slice(0, 4).toLowerCase();
    await search(otherLayout(name)!);
    expect(doc().querySelector('.result-row')).not.toBeNull();
    expect(doc().querySelector('.other-layout')!.textContent).toContain(`“${name}”`);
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
      .toBe('بيانات الدخول هذه تخص mail.example.org');
    expect(doc().querySelector('.confirm-fill')!.textContent).toBe('املأ هنا مع ذلك');
  });
});

describe('an address that dresses up as a saved one', () => {
  const alarm = () => doc().querySelector<HTMLElement>('.look-alike')!;
  const calm = () => doc().querySelector<HTMLElement>('.nothing-saved')!;
  const nothing = () => { menuMatch = { mode: 'open', matches: [], others: [] } as typeof menuMatch; };

  it('says which site this is and which is theirs, with the way to the real one first', async () => {
    nothing();
    lookAlike = { uuid: 'u9', title: 'Lumen Bank', site: 'lumen.example' };
    await loadMenu('password');
    await vi.waitFor(() => expect(alarm().getAttribute('role')).toBe('alert'));
    expect(alarm().querySelector('strong')!.textContent).toBe('This is not Lumen Bank');
    expect([...alarm().querySelectorAll('.one-line')].map(line => line.textContent))
      .toEqual(['This page is example.com', 'Yours is lumen.example']);
    expect(calm().hasAttribute('inert')).toBe(true);
    expect([...alarm().querySelectorAll('button')].map(button => button.textContent)).toEqual(['Open the real one', 'This is right']);
    lookAlike = null;
  });

  it('both answers are always drawn, so the menu is as tall whether or not another site is saved', async () => {
    nothing();
    await loadMenu('password');
    const stack = doc().querySelector('.either')!;
    expect([...stack.children]).toEqual([calm(), alarm()]);
    expect(alarm().hasAttribute('inert')).toBe(true);
    expect(alarm().getAttribute('aria-hidden')).toBe('true');
    expect(calm().getAttribute('aria-hidden')).toBe('false');
    expect(alarm().querySelectorAll('.one-line')).toHaveLength(2);
  });

  it('is not asked in a frame from another site, nor where a login is saved', async () => {
    nothing();
    sent = [];
    await loadMenu('password', '&xframe=idp.example.net&xtop=shop.example.com');
    expect(sent.some(message => message.type === 'lookAlike')).toBe(false);
    expect(alarm()).toBeNull();
    menuMatch = undefined;
    await loadMenu('password');
    expect(sent.some(message => message.type === 'lookAlike')).toBe(false);
  });
});

describe('a passkey in the menu', () => {
  const foot = () => [...doc().querySelectorAll<HTMLButtonElement>('.footer-action')];

  it('takes the place of the foot\'s last button, so the menu keeps its size', async () => {
    await loadMenu('username', '&passkey=1');
    const before = foot().length;
    passkeys = 1;
    await loadMenu('username', '&passkey=1');
    await vi.waitFor(() => expect(foot().at(-1)!.textContent).toBe('Use a passkey'));
    expect(foot()).toHaveLength(before);
    foot().at(-1)!.click();
    const chosen = parentMessages('qafl:menu-passkey');
    expect(chosen).toHaveLength(1);
    // The page's half decides with the same gate as a fill; a scripted click says so itself.
    expect(chosen[0]!.isTrusted).toBe(false);
    passkeys = 0;
  });

  it('is not asked about when the page does not wait for one', async () => {
    passkeys = 1;
    sent = [];
    await loadMenu('username');
    expect(sent.some(message => message.type === 'menuPasskeys')).toBe(false);
    expect(foot().some(button => button.classList.contains('use-passkey'))).toBe(false);
    passkeys = 0;
  });
});
