// @vitest-environment jsdom

import { JSDOM } from 'jsdom';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import type { EntrySummary } from '../src/shared/contract';

const TOKEN = 'ab'.repeat(16);

let sent: Record<string, unknown>[];
let posted: Record<string, unknown>[];
let sessionKind: 'unlocked' | 'locked' | 'disconnected' = 'unlocked';
let entries: EntrySummary[] = [];
type MenuWindow = Window & {
  KeyboardEvent: typeof KeyboardEvent;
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

beforeEach(() => {
  sent = [];
  posted = [];
  sessionKind = 'unlocked';
  entries = [entry({ uuid: 'u1' }), entry({ uuid: 'u2', title: 'Other', username: 'bob', hasTotp: true })];
  vi.stubGlobal('chrome', {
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
          case 'secrets': return reply({ uuid: message.uuid, totp: '123456', totpPeriod: 30, totpRemaining: 21 });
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
  it('login kind lists up to 5 logins, then Search Qafl', async () => {
    entries = Array.from({ length: 7 }, (_, i) => entry({ uuid: 'u' + i, username: 'user' + i }));
    await loadMenu('password');
    const rows = doc().querySelectorAll('.entry-row');
    expect(rows.length).toBe(5);
    expect(rows[0].textContent).toContain('user0');
    expect(doc().body.textContent).toContain('Search Qafl…');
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

  it('locked kind shows one unlock row, unlocks and refreshes in place', async () => {
    sessionKind = 'locked';
    await loadMenu('password');
    const row = doc().querySelector('.locked-row')!;
    expect(row.textContent).toBe('Unlock Qafl to fill');
    expect(doc().querySelectorAll('.entry-row').length).toBe(0);
    (row as HTMLButtonElement).click();
    await vi.waitFor(() => expect(doc().querySelectorAll('.entry-row').length).toBe(2));
    expect(sent.some(m => m.type === 'unlock')).toBe(true);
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

  it('Arabic lang param renders RTL with Arabic strings', async () => {
    await loadMenu('password', '&lang=ar');
    expect(doc().documentElement.dir).toBe('rtl');
    expect(doc().documentElement.lang).toBe('ar');
    expect(doc().body.textContent).toContain('بحث في قفل…');
  });
});
