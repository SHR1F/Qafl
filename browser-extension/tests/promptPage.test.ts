// @vitest-environment jsdom

import { JSDOM } from 'jsdom';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import type { SaveDraft } from '../src/shared/contract';

const TOKEN = 'cd'.repeat(16);

let sent: Record<string, unknown>[];
let posted: Record<string, unknown>[];
type PromptWindow = Window & {
  MessageEvent: typeof MessageEvent;
  Event: typeof Event;
  HTMLElement: typeof HTMLElement;
  DOMRect: typeof DOMRect;
};
let win: PromptWindow;

const saveDraft: SaveDraft = {
  site: 'example.com', url: 'https://example.com/login', username: 'alice', password: 'secret-1',
};
const updateDraft: SaveDraft = { ...saveDraft, password: 'secret-2', updateUuid: 'u-existing' };

async function loadPrompt(extra = '') {
  vi.resetModules();
  const dom = new JSDOM('<!doctype html><main id="prompt"></main>', {
    url: `chrome-extension://fixture/prompt.html#token=${TOKEN}${extra}`,
  });
  win = dom.window as unknown as PromptWindow;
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
    () => new win.DOMRect(0, 0, 360, 300),
  );
  await import('../src/prompt/prompt');
}

function deliverDraft(draft: SaveDraft) {
  const event = new win.MessageEvent('message', {
    data: { type: 'qafl:prompt-draft', token: TOKEN, draft },
  });
  Object.defineProperty(event, 'source', { value: win.parent });
  win.dispatchEvent(event);
}

let storedLanguage: 'en' | 'ar' | undefined;
let targets: { uuid: string; title: string; username: string }[] = [];

beforeEach(() => {
  storedLanguage = undefined;
  targets = [];
  sent = [];
  posted = [];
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
          case 'groups':
            return reply([
              { name: 'Root', uuid: 'root-uuid', path: '' },
              { name: 'Browser', uuid: 'browser-uuid', path: 'Browser' },
              { name: 'Work', uuid: 'work-uuid', path: 'Work' },
            ]);
          case 'secrets': return reply({ uuid: message.uuid, password: 'old-secret' });
          case 'saveLogin': return reply({ saved: true });
          case 'neverSave': return reply({});
          case 'saveTargets': return reply(targets);
          default: return reply(undefined);
        }
      },
    },
  });
});

const doc = () => win.document;
const heading = () => doc().querySelector('.prompt-heading')!.textContent;

describe('save prompt page', () => {
  it('save layout: heading, editable fields, Browser group default, Save and Never map to requests', async () => {
    await loadPrompt();
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(heading()).toContain('Save login for example.com?'));

    const inputs = doc().querySelectorAll<HTMLInputElement>('#prompt input');
    const byLabel = (label: string) => Array.from(inputs).find(i => i.getAttribute('aria-label') === label);
    expect(byLabel('Username')!.value).toBe('alice');
    expect(byLabel('Password')!.value).toBe('secret-1');
    expect(byLabel('Password')!.type).toBe('password');
    const title = Array.from(inputs).find(i => i.value === 'example.com');
    expect(title).toBeTruthy();

    const select = doc().querySelector<HTMLSelectElement>('select')!;
    expect(select.value).toBe('browser-uuid');

    byLabel('Username')!.value = 'alice2';
    const save = Array.from(doc().querySelectorAll<HTMLButtonElement>('button')).find(b => b.textContent === 'Save')!;
    save.click();
    await vi.waitFor(() => expect(sent.some(m => m.type === 'saveLogin')).toBe(true));
    const call = sent.find(m => m.type === 'saveLogin')!;
    expect(call.groupUuid).toBe('browser-uuid');
    expect(call.title).toBe('example.com');
    expect((call.draft as SaveDraft).username).toBe('alice2');
    await vi.waitFor(() => expect(posted.some(m => m.type === 'qafl:prompt-close')).toBe(true));
  });

  it('Never for this site (inside the ⋯ menu) calls neverSave and closes', async () => {
    await loadPrompt();
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(heading()).toContain('Save login'));
    const more = doc().querySelector<HTMLButtonElement>('.more-button')!;
    more.click();
    const never = Array.from(doc().querySelectorAll<HTMLButtonElement>('button'))
      .find(b => b.textContent === 'Never for this site')!;
    expect(never).toBeTruthy();
    never.click();
    await vi.waitFor(() => expect(sent).toContainEqual({ type: 'neverSave', site: 'example.com' }));
    await vi.waitFor(() => expect(posted.some(m => m.type === 'qafl:prompt-close')).toBe(true));
  });

  it('Not now closes without saving', async () => {
    await loadPrompt();
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(heading()).toContain('Save login'));
    Array.from(doc().querySelectorAll<HTMLButtonElement>('button')).find(b => b.textContent === 'Not now')!.click();
    expect(posted.some(m => m.type === 'qafl:prompt-close')).toBe(true);
    expect(sent.some(m => m.type === 'saveLogin')).toBe(false);
  });

  it('update layout shows old and new passwords and Update saves with the existing uuid', async () => {
    await loadPrompt();
    deliverDraft(updateDraft);
    await vi.waitFor(() => expect(heading()).toContain('Update password for alice?'));
    expect(sent).toContainEqual(expect.objectContaining({ type: 'secrets', uuid: 'u-existing' }));
    const inputs = Array.from(doc().querySelectorAll<HTMLInputElement>('#prompt input'));
    const old = inputs.find(i => i.getAttribute('aria-label') === 'Current password')!;
    const next = inputs.find(i => i.getAttribute('aria-label') === 'New password')!;
    expect(old.value).toBe('old-secret');
    expect(old.readOnly).toBe(true);
    expect(next.value).toBe('secret-2');
    Array.from(doc().querySelectorAll<HTMLButtonElement>('button')).find(b => b.textContent === 'Update')!.click();
    await vi.waitFor(() => expect(sent.some(m => m.type === 'saveLogin')).toBe(true));
    const call = sent.find(m => m.type === 'saveLogin')!;
    expect((call.draft as SaveDraft).updateUuid).toBe('u-existing');
    expect((call.draft as SaveDraft).password).toBe('secret-2');
  });

  it('reveal toggles password visibility', async () => {
    await loadPrompt();
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(heading()).toContain('Save login'));
    const password = Array.from(doc().querySelectorAll<HTMLInputElement>('input'))
      .find(i => i.getAttribute('aria-label') === 'Password')!;
    const reveal = doc().querySelector<HTMLButtonElement>('.reveal')!;
    reveal.click();
    expect(password.type).toBe('text');
    reveal.click();
    expect(password.type).toBe('password');
  });

  it('Settings → Language العربية renders the RTL save heading', async () => {
    storedLanguage = 'ar';
    await loadPrompt();
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(heading()).toContain('example.com'));
    expect(doc().documentElement.dir).toBe('rtl');
    expect(doc().documentElement.lang).toBe('ar');
  });
});

// Before this change the card offered only "save new" or "update the login
// with this username": a password saved under an old email could not be
// updated, and a second account could not be saved next to the first.
describe('save card: choosing which login to update', () => {
  it('lists the site\'s logins with "A new login" first, and saves as new by default', async () => {
    targets = [{ uuid: 'u-work', title: 'Work', username: 'old@example.com' }];
    await loadPrompt();
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(doc().querySelector('#save-target')).not.toBeNull());
    const select = doc().querySelector<HTMLSelectElement>('#save-target')!;
    expect([...select.options].map(option => option.textContent)).toEqual(['A new login', 'Update Work (old@example.com)']);
    expect(select.value).toBe('');
  });

  it('picking a login switches the card to update it, keeping that login\'s username and title', async () => {
    targets = [{ uuid: 'u-work', title: 'Work', username: 'old@example.com' }];
    await loadPrompt();
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(doc().querySelector('#save-target')).not.toBeNull());
    const select = doc().querySelector<HTMLSelectElement>('#save-target')!;
    select.value = 'u-work';
    select.dispatchEvent(new win.Event('change'));
    await vi.waitFor(() => expect(heading()).toBe('Update password for old@example.com?'));
    expect(sent).toContainEqual({ type: 'secrets', uuid: 'u-work', fields: ['password'] });
    Array.from(doc().querySelectorAll<HTMLButtonElement>('button')).find(b => b.textContent === 'Update')!.click();
    await vi.waitFor(() => expect(sent.some(m => m.type === 'saveLogin')).toBe(true));
    const call = sent.find(m => m.type === 'saveLogin')!;
    expect(call.draft).toMatchObject({ updateUuid: 'u-work', username: 'old@example.com', password: 'secret-1' });
    expect(call.title).toBe('Work');
  });

  it('an update card can be turned into a new login', async () => {
    targets = [{ uuid: 'u-existing', title: 'Example', username: 'alice' }];
    await loadPrompt();
    deliverDraft(updateDraft);
    await vi.waitFor(() => expect(heading()).toContain('Update password'));
    const select = doc().querySelector<HTMLSelectElement>('#save-target')!;
    expect(select.value).toBe('u-existing');
    select.value = '';
    select.dispatchEvent(new win.Event('change'));
    await vi.waitFor(() => expect(heading()).toBe('Save login for example.com?'));
    Array.from(doc().querySelectorAll<HTMLButtonElement>('button')).find(b => b.textContent === 'Save')!.click();
    await vi.waitFor(() => expect(sent.some(m => m.type === 'saveLogin')).toBe(true));
    expect((sent.find(m => m.type === 'saveLogin')!.draft as SaveDraft).updateUuid).toBeUndefined();
  });

  it('with no saved login for the site there is nothing to choose', async () => {
    await loadPrompt();
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(heading()).toContain('Save login'));
    expect(doc().querySelector('#save-target')).toBeNull();
  });

  it('a suggested password kept before the account was typed: adds the account, password shown once', async () => {
    targets = [{ uuid: 'u-new', title: 'example.com', username: '' }];
    await loadPrompt();
    deliverDraft({ ...saveDraft, password: 'old-secret', updateUuid: 'u-new' });
    await vi.waitFor(() => expect(heading()).toBe('Add alice to the new login for example.com?'));
    const labels = [...doc().querySelectorAll('#prompt input[type="password"]')].map(input => input.getAttribute('aria-label'));
    expect(labels).toEqual(['Password']);
    Array.from(doc().querySelectorAll<HTMLButtonElement>('button')).find(b => b.textContent === 'Save')!.click();
    await vi.waitFor(() => expect(sent.some(m => m.type === 'saveLogin')).toBe(true));
    expect(sent.find(m => m.type === 'saveLogin')!.draft).toMatchObject({ updateUuid: 'u-new', username: 'alice' });
  });

  it('drawing the card again adds no page listener, and a click outside closes the ⋯ menu', async () => {
    await loadPrompt();
    const add = vi.spyOn(win.document, 'addEventListener');
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(heading()).toContain('Save login'));
    deliverDraft(saveDraft);
    deliverDraft(saveDraft);
    await vi.waitFor(() => expect(heading()).toContain('Save login'));
    expect(add.mock.calls.filter(([type]) => type === 'pointerdown')).toHaveLength(0);
    const more = doc().querySelector<HTMLButtonElement>('.more-button')!;
    more.click();
    const menu = doc().querySelector<HTMLElement>('.more-menu')!;
    expect(menu.hidden).toBe(false);
    doc().querySelector('#prompt')!.dispatchEvent(new win.Event('pointerdown', { bubbles: true }));
    expect(menu.hidden).toBe(true);
  });
});

