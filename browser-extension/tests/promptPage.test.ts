// @vitest-environment jsdom

import { JSDOM } from 'jsdom';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import type { SaveDraft } from '../src/shared/contract';

const TOKEN = 'cd'.repeat(16);

let sent: Record<string, unknown>[];
let posted: Record<string, unknown>[];
type PromptWindow = Window & {
  MessageEvent: typeof MessageEvent;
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

beforeEach(() => {
  storedLanguage = undefined;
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
