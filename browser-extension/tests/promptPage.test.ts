// @vitest-environment jsdom

import { JSDOM } from 'jsdom';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import type { SaveDraft } from '../src/shared/contract';
import { folderLabel } from '../src/shared/folders';

const TOKEN = 'cd'.repeat(16);

let sent: Record<string, unknown>[];
let posted: Record<string, unknown>[];
type PromptWindow = Window & {
  MessageEvent: typeof MessageEvent;
  Event: typeof Event;
  HTMLElement: typeof HTMLElement;
  DOMRect: typeof DOMRect;
  KeyboardEvent: typeof KeyboardEvent;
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
let saveWorks = true;
let vaultLocked = false;
let undoable = false;
let undone: boolean | Promise<boolean> = true;
let notify: ((message: unknown) => void) | undefined;

beforeEach(() => {
  storedLanguage = undefined;
  targets = [];
  saveWorks = true;
  vaultLocked = false;
  undoable = false;
  undone = true;
  sent = [];
  posted = [];
  vi.stubGlobal('chrome', {
    storage: {
      sync: { get: async () => ({ settings: storedLanguage ? { language: storedLanguage } : undefined }) },
      onChanged: { addListener: () => {}, removeListener: () => {} },
    },
    runtime: {
      id: 'fixture',
      onMessage: { addListener: (listener: (message: unknown) => void) => { notify = listener; } },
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
          case 'saveLogin': return reply({ saved: saveWorks && !vaultLocked, undo: undoable });
          case 'undoSave': return reply({ undone: await undone });
          case 'unlock':
          case 'getSession':
            return reply({ connection: vaultLocked ? { kind: 'locked' } : { kind: 'unlocked', databases: ['Personal'] } });
          case 'neverSave': return reply({});
          case 'saveTargets': return reply(targets);
          default: return reply(undefined);
        }
      },
    },
  });
});

const doc = () => win.document;
const heading = () => doc().querySelector('.prompt-heading')?.textContent ?? '';
const button = (text: string) => Array.from(doc().querySelectorAll<HTMLButtonElement>('button'))
  .find(item => item.textContent === text)!;
const field = (name: string) => doc().querySelector<HTMLInputElement>(`#field-${name}`)!;
const saved = () => sent.find(m => m.type === 'saveLogin') as { draft: SaveDraft; groupUuid?: string } | undefined;
const closed = () => posted.some(m => m.type === 'qafl:prompt-close');

async function show(draft: SaveDraft) {
  await loadPrompt();
  deliverDraft(draft);
  await vi.waitFor(() => expect(heading()).not.toBe(''));
}

describe('save card: folders', () => {
  it('goes by the folder\'s own name, and by its path only when two share a name', () => {
    const groups = [
      { name: 'Personal', uuid: 'a', path: '' },
      { name: 'Banks', uuid: 'b', path: 'Family/Banks' },
      { name: 'Mail', uuid: 'c', path: 'Family/Mail' },
      { name: 'Mail', uuid: 'd', path: 'Work/Mail' },
    ];
    expect(groups.map(group => folderLabel(group, groups))).toEqual(['', 'Banks', 'Family/Mail', 'Work/Mail']);
  });
});

describe('save card: a new login', () => {
  it('asks one question, names the site, and offers one green button', async () => {
    await show(saveDraft);
    expect(heading()).toBe('Save this login?');
    expect(doc().querySelector('.prompt-site')?.textContent).toBe('example.com');
    expect(doc().querySelectorAll('button.primary')).toHaveLength(1);
    expect(doc().querySelector('.prompt-header svg.live-mark')?.getAttribute('data-state')).toBe('open');
    expect(field('username').value).toBe('alice');
    expect(field('password').value).toBe('secret-1');
    expect(field('password').type).toBe('password');
    expect(doc().querySelector<HTMLSelectElement>('#field-folder')!.value).toBe('root-uuid');
    expect(doc().querySelector('#field-folder option')!.textContent).toBe('Top level');
    expect(doc().querySelector('#to-update')).toBeNull();
    // Nothing about the vault's other passwords is asked for.
    expect(sent.some(m => m.type === 'secrets')).toBe(false);
  });

  it('saves what the fields hold, says where, and goes by itself', async () => {
    await show(saveDraft);
    vi.useFakeTimers();
    field('username').value = 'alice2';
    field('username').dispatchEvent(new win.Event('input'));
    button('Save').click();
    await vi.advanceTimersByTimeAsync(10);
    expect(saved()).toMatchObject({ groupUuid: 'root-uuid', draft: { username: 'alice2', password: 'secret-1' } });
    expect(heading()).toBe('Saved in Personal');
    expect(posted.some(m => m.type === 'qafl:prompt-done')).toBe(true);
    expect(doc().querySelector('button, input')).toBeNull();
    expect(closed()).toBe(false);
    await vi.advanceTimersByTimeAsync(3000);
    expect(closed()).toBe(true);
    vi.useRealTimers();
  });

  it('Enter in a field saves', async () => {
    await show(saveDraft);
    field('username').form!.requestSubmit();
    await vi.waitFor(() => expect(saved()).toBeTruthy());
  });

  it('Never here is one press, and says what it did', async () => {
    await show(saveDraft);
    button('Never here').click();
    await vi.waitFor(() => expect(sent).toContainEqual({ type: 'neverSave', site: 'example.com' }));
    await vi.waitFor(() => expect(heading()).toBe('Qafl will not ask on example.com again'));
    expect(saved()).toBeUndefined();
  });

  it('Not now and Esc close it without saving', async () => {
    await show(saveDraft);
    button('Not now').click();
    expect(closed()).toBe(true);
    posted = [];
    win.document.dispatchEvent(new win.KeyboardEvent('keydown', { key: 'Escape', bubbles: true }));
    expect(closed()).toBe(true);
    expect(saved()).toBeUndefined();
  });

  it('the eye shows and hides the password', async () => {
    await show(saveDraft);
    const reveal = doc().querySelector<HTMLButtonElement>('.reveal')!;
    reveal.click();
    expect(field('password').type).toBe('text');
    reveal.click();
    expect(field('password').type).toBe('password');
  });

  it('a refused save keeps the card with everything typed, and says why', async () => {
    saveWorks = false;
    await show(saveDraft);
    button('Save').click();
    await vi.waitFor(() => expect(doc().querySelector('#prompt-status')?.textContent)
      .toBe('Not saved. Check that the vault is open, then try again.'));
    expect(button('Save').disabled).toBe(false);
    expect(field('username').value).toBe('alice');
    expect(closed()).toBe(false);
  });

  it('Settings → Language العربية: right to left, with the site and the password left to right', async () => {
    storedLanguage = 'ar';
    await show(saveDraft);
    expect(heading()).toBe('هل تحفظ بيانات الدخول هذه؟');
    expect(doc().documentElement.dir).toBe('rtl');
    expect(doc().querySelector<HTMLElement>('.prompt-site')?.dir).toBe('ltr');
    expect(field('username').dir).toBe('ltr');
    expect(field('password').dir).toBe('ltr');
  });
});

describe('save card: a new password for a saved login', () => {
  it('asks about that login, never shows or asks for its old password, and updates it', async () => {
    targets = [{ uuid: 'u-existing', title: 'Example', username: 'alice' }];
    await show(updateDraft);
    expect(heading()).toBe('New password for Example?');
    const choice = doc().querySelector<HTMLElement>('.choice')!;
    expect(choice.getAttribute('aria-pressed')).toBe('true');
    expect(choice.querySelector('.line-detail')?.textContent).toBe('alice');
    expect(doc().querySelector('.prompt-note')?.textContent).toContain('stays in the item’s history');
    expect(sent.some(m => m.type === 'secrets')).toBe(false);
    button('Update').click();
    await vi.waitFor(() => expect(saved()).toBeTruthy());
    expect(saved()).toMatchObject({ draft: { updateUuid: 'u-existing', username: 'alice', password: 'secret-2' } });
  });

  it('still updates the matched login when the site\'s list does not come', async () => {
    await show(updateDraft);
    expect(heading()).toBe('New password for example.com?');
    button('Update').click();
    await vi.waitFor(() => expect(saved()?.draft.updateUuid).toBe('u-existing'));
  });

  it('can be saved as a second account instead', async () => {
    targets = [{ uuid: 'u-existing', title: 'Example', username: 'alice' }];
    await show(updateDraft);
    doc().querySelector<HTMLButtonElement>('#save-new')!.click();
    expect(heading()).toBe('Save this login?');
    expect(doc().activeElement).toBe(field('username'));
    button('Save').click();
    await vi.waitFor(() => expect(saved()).toBeTruthy());
    expect(saved()!.draft.updateUuid).toBeUndefined();
  });

  it('a new account on a site with saved logins can update one of them, which keeps its own name', async () => {
    targets = [{ uuid: 'u-work', title: 'Work', username: 'old@example.com' }];
    await show(saveDraft);
    expect(heading()).toBe('Save this login?');
    doc().querySelector<HTMLButtonElement>('#to-update')!.click();
    expect(heading()).toBe('Which account changed?');
    expect(doc().querySelector('button.primary')).toBeNull();
    doc().querySelector<HTMLButtonElement>('.choice')!.click();
    expect(heading()).toBe('New password for Work?');
    button('Update').click();
    await vi.waitFor(() => expect(saved()).toBeTruthy());
    expect(saved()).toMatchObject({ draft: { updateUuid: 'u-work', username: 'old@example.com', password: 'secret-1' } });
  });

  it('asks which account when the page never said and several are saved', async () => {
    targets = [{ uuid: 'u1', title: 'Bank', username: 'sara' }, { uuid: 'u2', title: 'Bank', username: 'khalid' }];
    await show({ ...saveDraft, username: '' });
    expect(heading()).toBe('Which account changed?');
    expect([...doc().querySelectorAll('.choice .line-detail')].map(item => item.textContent)).toEqual(['sara', 'khalid']);
    expect(doc().querySelector('#save-new')?.textContent).toBe('None of these: save a new login');
    doc().querySelectorAll<HTMLButtonElement>('.choice')[1]!.click();
    button('Update').click();
    await vi.waitFor(() => expect(saved()?.draft).toMatchObject({ updateUuid: 'u2', username: 'khalid' }));
  });

  it('a suggested password kept before the account was typed: adds the account to it', async () => {
    targets = [{ uuid: 'u-new', title: 'example.com', username: '' }];
    await show({ ...saveDraft, password: 'old-secret', updateUuid: 'u-new' });
    expect(heading()).toBe('Add alice to example.com?');
    button('Add').click();
    await vi.waitFor(() => expect(saved()?.draft).toMatchObject({ updateUuid: 'u-new', username: 'alice' }));
  });

  it('a second draft never replaces the card in front', async () => {
    await show(saveDraft);
    deliverDraft({ ...saveDraft, username: 'mallory' });
    await new Promise(resolve => setTimeout(resolve, 10));
    expect(field('username').value).toBe('alice');
  });
});

describe('save card: the vault locked before it was saved', () => {
  const waiting = async (draft = saveDraft) => {
    await show(draft);
    vaultLocked = true;
    field('username')?.dispatchEvent(new win.Event('input'));
    doc().querySelector<HTMLButtonElement>('button.primary')!.click();
    await vi.waitFor(() => expect(heading()).toBe('Not saved yet'));
  };

  it('keeps the login on the card, and saves it when the vault is opened from there', async () => {
    await waiting();
    expect(doc().querySelector('.kept')?.textContent)
      .toBe('The vault is locked. Qafl keeps this login here and saves it when you open the vault.');
    expect(doc().querySelector('.live-mark')?.getAttribute('data-state')).toBe('locked');
    button('Open the vault').click();
    await vi.waitFor(() => expect(doc().querySelector('#prompt-status')?.textContent).toBe('The vault is still locked.'));
    expect(button('Open the vault').disabled).toBe(false);
    vaultLocked = false;
    button('Open the vault').click();
    await vi.waitFor(() => expect(heading()).toBe('Saved in Personal'));
    // The logo ends open, whatever moved.
    expect(doc().querySelector('.live-mark')?.getAttribute('data-state')).toBe('open');
    expect(sent.filter(m => m.type === 'saveLogin').at(-1)!.draft).toMatchObject({ username: 'alice', password: 'secret-1' });
  });

  it('goes on by itself when the vault is opened elsewhere, with the answer that was given', async () => {
    targets = [{ uuid: 'u-existing', title: 'Example', username: 'alice' }];
    await waiting(updateDraft);
    vaultLocked = false;
    notify!({ type: 'sessionChanged', session: { connection: { kind: 'unlocked', databases: ['Personal'] } } });
    await vi.waitFor(() => expect(heading()).toBe('Saved in Personal'));
    expect(sent.filter(m => m.type === 'saveLogin').at(-1)!.draft).toMatchObject({ updateUuid: 'u-existing', password: 'secret-2' });
  });

  it('Drop it closes the card', async () => {
    await waiting();
    button('Drop it').click();
    expect(closed()).toBe(true);
  });
});

describe('save card: undo', () => {
  const savedCard = async (draft = saveDraft) => {
    undoable = true;
    await show(draft);
    vi.useFakeTimers();
    doc().querySelector<HTMLButtonElement>('button.primary')!.click();
    await vi.advanceTimersByTimeAsync(10);
    expect(heading()).toBe('Saved in Personal');
  };

  it('stays longer while the save can be taken back, then goes by itself', async () => {
    await savedCard();
    expect(button('Undo')).toBeTruthy();
    await vi.advanceTimersByTimeAsync(6000);
    expect(closed()).toBe(false);
    await vi.advanceTimersByTimeAsync(1500);
    expect(closed()).toBe(true);
    vi.useRealTimers();
  });

  it('does not go from under the keyboard', async () => {
    await savedCard();
    button('Undo').focus();
    await vi.advanceTimersByTimeAsync(9000);
    expect(closed()).toBe(false);
    button('Undo').blur();
    await vi.advanceTimersByTimeAsync(1500);
    expect(closed()).toBe(true);
    vi.useRealTimers();
  });

  it('says that Qafl asks first when the answer takes a while, and what came of it', async () => {
    let answer!: (value: boolean) => void;
    undone = new Promise<boolean>(resolve => { answer = resolve; });
    await savedCard();
    button('Undo').click();
    await vi.advanceTimersByTimeAsync(20_000);
    expect(doc().querySelector('#prompt-status')?.textContent).toBe('Qafl asks first, in its own window.');
    expect(closed()).toBe(false);
    answer(true);
    await vi.advanceTimersByTimeAsync(10);
    expect(heading()).toBe('Undone: it is out of the vault');
    expect(doc().querySelector('button')).toBeNull();
    await vi.advanceTimersByTimeAsync(3000);
    expect(closed()).toBe(true);
    vi.useRealTimers();
  });

  it('an update brings the old password back, and a refusal is said as it is', async () => {
    targets = [{ uuid: 'u-existing', title: 'Example', username: 'alice' }];
    await savedCard(updateDraft);
    button('Undo').click();
    await vi.advanceTimersByTimeAsync(10);
    expect(heading()).toBe('Undone: the old password is back');
    vi.useRealTimers();
    undone = false;
    await savedCard();
    button('Undo').click();
    await vi.advanceTimersByTimeAsync(10);
    expect(heading()).toBe('Not undone. It is still in the vault');
    vi.useRealTimers();
  });
});
