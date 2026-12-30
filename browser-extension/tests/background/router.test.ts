import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { handleMessage } from '../../src/background/router';
import type { RouterDeps } from '../../src/background/router';
import { Filler, FrameRegistry } from '../../src/background/fill';
import { SavePipeline } from '../../src/background/savePipeline';
import { SaveUndo } from '../../src/background/saveUndo';
import { DEFAULT_SETTINGS } from '../../src/shared/settings';
import { clipboardDigest } from '../../src/shared/clipboard';
import type { Session } from '../../src/background/session';
import type { EntrySummary, SessionState } from '../../src/shared/contract';

const runtimeId = 'fixture-extension-id';
const extensionOrigin = 'chrome-extension://' + runtimeId;
const tabUrl = 'https://app.example/sign-in';

const unlockedState: SessionState = {
  connection: { kind: 'unlocked', databases: ['Vault'] },
  desktopVersion: '1.2.1',
  protocol: 2,
  compatibility: 'ok',
};

const summary: EntrySummary = {
  uuid: 'u1', title: 'Example', username: 'alice', url: 'https://app.example/sign-in',
  group: '', database: 'Vault', hasTotp: false, hasPasskey: false, favorite: false, expired: false,
};

function fakeSession() {
  return {
    clipboardClearSeconds: 30,
    refresh: vi.fn(async () => unlockedState),
    associate: vi.fn(async () => unlockedState),
    unlock: vi.fn(async () => unlockedState),
    popupHome: vi.fn(async () => ({ site: 'app.example', forSite: [summary], favorites: [], recent: [] })),
    search: vi.fn(async () => [summary]),
    siteLogins: vi.fn(async () => [summary]),
    entrySecrets: vi.fn(async (uuid: string) => ({ uuid, username: 'alice', password: 'fixture-secret' })),
    secretValue: vi.fn(async () => 'fixture-secret'),
    groups: vi.fn(async () => [{ name: 'Browser', uuid: 'g1', path: 'Browser' }]),
    saveLogin: vi.fn(async () => {}),
    deleteLogin: vi.fn(async () => true),
    showEntry: vi.fn(async () => {}),
    summaryFor: vi.fn(() => summary),
    offeredUrls: vi.fn((): string[] => []),
    findForSave: vi.fn(async () => []),
    getState: vi.fn(() => unlockedState),
    passkey: vi.fn(async () => ({ type: 'public-key', id: 'cred-1' })),
  };
}

function setup(target: 'background' | 'offscreen' = 'background') {
  const session = fakeSession();
  const frames = new FrameRegistry();
  const sendToFrame = vi.fn(async (_tabId: number, _frameId: number, _message: unknown) => true);
  const filler = new Filler({
    session: session as unknown as Session,
    frames,
    getTab: async () => ({ url: tabUrl }),
    sendToFrame,
  });
  const storageData = new Map<string, unknown>();
  const sendDraft = vi.fn(async () => true);
  const pipeline = new SavePipeline({
    session: session as unknown as Session,
    getSettings: async () => DEFAULT_SETTINGS,
    storage: {
      get: async key => ({ [key]: storageData.get(key) }),
      set: async items => {
        for (const [k, v] of Object.entries(items)) storageData.set(k, v);
      },
      remove: async key => {
        storageData.delete(key);
      },
    },
    sendToTopFrame: sendDraft,
  });
  const deps: RouterDeps = {
    session: session as unknown as Session,
    filler,
    frames,
    pipeline,
    saveUndo: new SaveUndo(session as unknown as Session),
    getSettings: async () => DEFAULT_SETTINGS,
    setSettings: vi.fn(async patch => ({ ...DEFAULT_SETTINGS, ...patch })),
    getTab: async () => ({ url: tabUrl }),
    clipboardTarget: target,
    writeViaOffscreen: vi.fn(async () => true),
    writeDirect: vi.fn(async () => {}),
    armBackgroundClear: vi.fn(),
    armOffscreen: vi.fn(async () => true),
  };
  return { session, frames, sendToFrame, sendDraft, deps };
}

const extensionSender = {
  id: runtimeId, url: extensionOrigin + '/popup.html', origin: extensionOrigin,
};
const menuSender = {
  id: runtimeId, url: extensionOrigin + '/menu.html', origin: extensionOrigin,
  frameId: 9, tab: { id: 42, url: tabUrl },
};
function contentSender(overrides: Record<string, unknown> = {}) {
  return {
    id: runtimeId, url: tabUrl, origin: 'https://app.example', frameId: 0,
    documentId: 'doc-1', documentLifecycle: 'active', tab: { id: 42, url: tabUrl },
    ...overrides,
  };
}

beforeEach(() => {
  vi.stubGlobal('chrome', { runtime: { id: runtimeId } });
});
afterEach(() => {
  vi.unstubAllGlobals();
});

describe('router validation and trust boundaries', () => {
  it('unknown types from an extension page get { ok: false }', async () => {
    const { deps } = setup();
    expect(await handleMessage({ type: 'teleport' }, extensionSender, deps))
      .toEqual({ ok: false, error: 'Unknown message type' });
  });

  it('drops messages from foreign extensions and shapeless input', async () => {
    const { deps } = setup();
    expect(await handleMessage({ type: 'getSession' }, { ...extensionSender, id: 'other' }, deps)).toBeUndefined();
    expect(await handleMessage('getSession', extensionSender, deps)).toBeUndefined();
    expect(await handleMessage(null, extensionSender, deps)).toBeUndefined();
    expect(await handleMessage({ type: 42 }, extensionSender, deps)).toBeUndefined();
  });

  it('content scripts cannot use Requests', async () => {
    const { deps, session } = setup();
    const reply = await handleMessage({ type: 'getSession' }, contentSender(), deps);
    expect(reply).toMatchObject({ ok: false });
    expect(session.refresh).not.toHaveBeenCalled();
    const secrets = await handleMessage({ type: 'secrets', uuid: 'u1', fields: ['password'] }, contentSender(), deps);
    expect(secrets).toMatchObject({ ok: false });
    expect(session.entrySecrets).not.toHaveBeenCalled();
  });

  it('refuses malformed request fields without touching the session', async () => {
    const { deps, session } = setup();
    const bad: unknown[] = [
      { type: 'search', query: 'x', limit: 'ten' },
      { type: 'search', query: 5, limit: 10 },
      { type: 'secrets', uuid: 'u1', fields: 'password' },
      { type: 'secrets', uuid: 'u1', fields: ['ruby'] },
      { type: 'secrets', uuid: 'u1', fields: [] },
      { type: 'copy', uuid: 'u1', field: 'notes' },
      { type: 'fillTab', tabId: '42', uuid: 'u1', kind: 'login' },
      { type: 'fillTab', tabId: 42, uuid: 'u1', kind: 'magic' },
      { type: 'popupHome', tabId: -1 },
      { type: 'siteLogins', url: 'file:///etc/passwd' },
      { type: 'generate', options: { mode: 'password' } },
      { type: 'setSettings', patch: { fieldIcon: 'yes' } },
      { type: 'saveLogin', draft: { site: 'app.example' }, title: 'T' },
      { type: 'neverSave', site: 7 },
    ];
    for (const message of bad) {
      const reply = await handleMessage(message, extensionSender, deps) as { ok: boolean };
      expect(reply.ok, JSON.stringify(message)).toBe(false);
    }
    expect(session.search).not.toHaveBeenCalled();
    expect(session.entrySecrets).not.toHaveBeenCalled();
    expect(session.secretValue).not.toHaveBeenCalled();
    expect(session.saveLogin).not.toHaveBeenCalled();
  });

  it('rejects opaque-origin and non-active content senders for page events', async () => {
    const { deps } = setup();
    const message = { type: 'fieldsDetected', intent: 'login', kinds: ['password'] };
    expect(await handleMessage(message, contentSender({ origin: 'null' }), deps)).toMatchObject({ ok: false });
    expect(await handleMessage(message, contentSender({ documentLifecycle: 'prerender' }), deps)).toMatchObject({ ok: false });
    expect(await handleMessage(message, contentSender({
      origin: 'http://app.example', url: 'http://app.example/sign-in',
    }), deps)).toMatchObject({ ok: false });
  });
});

describe('router requests', () => {
  it('getSession/search/popupHome round-trip typed replies', async () => {
    const { deps } = setup();
    expect(await handleMessage({ type: 'getSession' }, extensionSender, deps))
      .toEqual({ ok: true, value: unlockedState });
    expect(await handleMessage({ type: 'search', query: 'ali', limit: 5 }, extensionSender, deps))
      .toEqual({ ok: true, value: [summary] });
    expect(await handleMessage({ type: 'popupHome', tabId: 42 }, extensionSender, deps))
      .toMatchObject({ ok: true, value: { site: 'app.example', forSite: [summary] } });
  });

  it('generate runs locally and returns strength bits', async () => {
    const { deps } = setup();
    const reply = await handleMessage({
      type: 'generate',
      options: {
        mode: 'password', length: 20, letters: true, digits: true, symbols: true,
        avoidLookAlikes: true, words: 4, separator: '-', capitalize: false,
      },
    }, extensionSender, deps) as { ok: boolean; value: { password: string; strengthBits: number } };
    expect(reply.ok).toBe(true);
    expect(reply.value.password).toHaveLength(20);
    expect(reply.value.strengthBits).toBeGreaterThan(100);
  });

  it('copy (Firefox path) writes directly and arms by hash, never storing the secret', async () => {
    const { deps } = setup('background');
    const reply = await handleMessage(
      { type: 'copy', uuid: 'u1', field: 'password' }, extensionSender, deps,
    );
    expect(reply).toEqual({ ok: true, value: { clearsInSeconds: 30 } });
    expect(deps.writeDirect).toHaveBeenCalledExactlyOnceWith('fixture-secret');
    expect(deps.armBackgroundClear).toHaveBeenCalledExactlyOnceWith(
      await clipboardDigest('fixture-secret'), 30_000,
    );
    expect(deps.writeViaOffscreen).not.toHaveBeenCalled();
  });

  it('copy (Chromium path) writes through offscreen', async () => {
    const { deps } = setup('offscreen');
    await handleMessage({ type: 'copy', uuid: 'u1', field: 'password' }, extensionSender, deps);
    expect(deps.writeViaOffscreen).toHaveBeenCalledExactlyOnceWith(
      'fixture-secret', await clipboardDigest('fixture-secret'), 30_000,
    );
    expect(deps.writeDirect).not.toHaveBeenCalled();
  });

  it('copy follows Settings → Clear clipboard after: 10 s, or never', async () => {
    const { deps } = setup('background');
    deps.getSettings = async () => ({ ...DEFAULT_SETTINGS, clipboardClearSeconds: 10 });
    expect(await handleMessage({ type: 'copy', uuid: 'u1', field: 'password' }, extensionSender, deps))
      .toEqual({ ok: true, value: { clearsInSeconds: 10 } });
    expect(deps.armBackgroundClear).toHaveBeenLastCalledWith(await clipboardDigest('fixture-secret'), 10_000);
    deps.getSettings = async () => ({ ...DEFAULT_SETTINGS, clipboardClearSeconds: 0 });
    vi.mocked(deps.armBackgroundClear).mockClear();
    expect(await handleMessage({ type: 'copy', uuid: 'u1', field: 'password' }, extensionSender, deps))
      .toEqual({ ok: true, value: { clearsInSeconds: 0 } });
    expect(deps.armBackgroundClear).not.toHaveBeenCalled();
  });

  it('only 10, 30, 60 or 0 seconds are accepted for Clear clipboard after', async () => {
    const { deps } = setup();
    const reply = await handleMessage({ type: 'setSettings', patch: { clipboardClearSeconds: 45 } }, extensionSender, deps) as
      { ok: boolean };
    expect(reply.ok).toBe(false);
  });

  it('fillTab fills through the filler and reports the outcome', async () => {
    const { deps, sendToFrame } = setup();
    const reply = await handleMessage(
      { type: 'fillTab', tabId: 42, uuid: 'u1', kind: 'login' }, extensionSender, deps,
    );
    expect(reply).toEqual({ ok: true, value: { filled: true } });
    expect(sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 0, {
      type: 'fill', uuid: 'u1', username: 'alice', password: 'fixture-secret',
    });
  });

  it('saveLogin maps a desktop refusal to { saved: false }', async () => {
    const { deps, session } = setup();
    session.saveLogin.mockRejectedValueOnce(new Error('Desktop could not save the login'));
    const reply = await handleMessage({
      type: 'saveLogin',
      draft: { site: 'app.example', url: tabUrl, username: 'alice', password: 'fixture-secret' },
      title: 'Example',
    }, { ...menuSender, url: extensionOrigin + '/prompt.html' }, deps);
    expect(reply).toEqual({ ok: true, value: { saved: false } });
  });

  it('setSettings validates and merges a valid patch', async () => {
    const { deps } = setup();
    const reply = await handleMessage(
      { type: 'setSettings', patch: { fieldIcon: false, generator: { length: 32 } } },
      extensionSender, deps,
    ) as { ok: boolean; value: { fieldIcon: boolean; generator: { length: number } } };
    expect(reply.ok).toBe(true);
    expect(reply.value.fieldIcon).toBe(false);
    expect(deps.setSettings).toHaveBeenCalledWith(expect.objectContaining({
      fieldIcon: false, generator: { length: 32 },
    }));
  });

  it('session errors become typed failures, without secret text', async () => {
    const { deps, session } = setup();
    session.search.mockRejectedValueOnce(new Error('Vault is locked'));
    const reply = await handleMessage({ type: 'search', query: 'x', limit: 1 }, extensionSender, deps);
    expect(reply).toEqual({ ok: false, error: 'Vault is locked' });
  });
});

describe('router page events and menu relays', () => {
  it('fieldsDetected records the frame for fill preference', async () => {
    const { deps, frames, sendToFrame } = setup();
    const ack = await handleMessage(
      { type: 'fieldsDetected', intent: 'login', kinds: ['username', 'password'] },
      contentSender({ frameId: 4 }), deps,
    );
    expect(ack).toEqual({ ok: true });
    expect(frames.candidates(42, tabUrl, 'login')[0].frameId).toBe(4);
    await handleMessage({ type: 'fillTab', tabId: 42, uuid: 'u1', kind: 'login' }, extensionSender, deps);
    expect(sendToFrame).toHaveBeenCalledWith(42, 4, expect.objectContaining({ type: 'fill' }));
  });

  it('loginSubmitted + loginSucceeded produces a saveDraft to the top frame', async () => {
    const { deps, sendDraft } = setup();
    await handleMessage({
      type: 'loginSubmitted', url: tabUrl, username: 'alice', password: 'new-secret', intent: 'login',
    }, contentSender(), deps);
    await handleMessage({ type: 'loginSucceeded', url: tabUrl }, contentSender(), deps);
    expect(sendDraft).toHaveBeenCalledExactlyOnceWith(42, expect.objectContaining({
      site: 'app.example', username: 'alice',
    }));
  });

  it('menu relay: menuOpen from content, menuSelect from the menu iframe fills that frame', async () => {
    const { deps, sendToFrame } = setup();
    const token = 'tok-1234567890';
    expect(await handleMessage(
      { type: 'menuOpen', token, kind: 'password', url: tabUrl }, contentSender({ frameId: 6 }), deps,
    )).toEqual({ ok: true });
    const picked = await handleMessage(
      { type: 'menuSelect', token, uuid: 'u1', isTrusted: true }, menuSender, deps,
    );
    expect(picked).toEqual({ ok: true });
    expect(sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 6, {
      type: 'fill', uuid: 'u1', username: 'alice', password: 'fixture-secret',
    });
  });

  it('menu relay refuses untrusted clicks, wrong tabs and unknown tokens', async () => {
    const { deps, sendToFrame } = setup();
    const token = 'tok-abcdef';
    await handleMessage(
      { type: 'menuOpen', token, kind: 'password', url: tabUrl }, contentSender({ frameId: 6 }), deps,
    );
    expect(await handleMessage(
      { type: 'menuSelect', token, uuid: 'u1', isTrusted: false }, menuSender, deps,
    )).toMatchObject({ ok: false });
    expect(await handleMessage(
      { type: 'menuSelect', token, uuid: 'u1', isTrusted: true },
      { ...menuSender, tab: { id: 7, url: tabUrl } }, deps,
    )).toMatchObject({ ok: false });
    expect(await handleMessage(
      { type: 'menuSelect', token: 'nope', uuid: 'u1', isTrusted: true }, menuSender, deps,
    )).toMatchObject({ ok: false });
    expect(sendToFrame).not.toHaveBeenCalled();
  });
});

// Before this change a suggested password lived only in the page until the
// sign-up succeeded: a failed sign-up or a closed tab lost it for good.
describe('router: a suggested password is kept at once', () => {
  async function useGenerated(deps: RouterDeps, token: string, reply: unknown, sendToFrame: ReturnType<typeof setup>['sendToFrame']) {
    sendToFrame.mockResolvedValue(reply as boolean);
    await handleMessage({ type: 'menuOpen', token, kind: 'newPassword', url: tabUrl }, contentSender({ frameId: 6 }), deps);
    return handleMessage({ type: 'menuUseGenerated', token, password: 'Gen-erated-1!', isTrusted: true }, menuSender, deps);
  }

  it('saves the new password with the account typed in the form', async () => {
    const { deps, session, sendToFrame } = setup();
    expect(await useGenerated(deps, 'tok-gen-1', { filled: true, account: 'alice@app.example' }, sendToFrame)).toEqual({ ok: true });
    expect(session.saveLogin).toHaveBeenCalledExactlyOnceWith({
      url: tabUrl, username: 'alice@app.example', password: 'Gen-erated-1!', title: 'app.example',
    });
  });

  it('keeps nothing on a form that changes an existing password, where saving is off, or when nothing was filled', async () => {
    const { deps, session, sendToFrame } = setup();
    await useGenerated(deps, 'tok-gen-2', { filled: true, account: 'alice', change: true }, sendToFrame);
    await useGenerated(deps, 'tok-gen-3', false, sendToFrame);
    deps.getSettings = async () => ({ ...DEFAULT_SETTINGS, neverSaveSites: ['app.example'] });
    await useGenerated(deps, 'tok-gen-4', { filled: true, account: 'alice' }, sendToFrame);
    deps.getSettings = async () => ({ ...DEFAULT_SETTINGS, offerToSave: false });
    await useGenerated(deps, 'tok-gen-5', { filled: true, account: 'alice' }, sendToFrame);
    expect(session.saveLogin).not.toHaveBeenCalled();
  });

  it('the popup\'s generator fill keeps it too', async () => {
    const { deps, session, frames, sendToFrame } = setup();
    frames.record({ tabId: 42, frameId: 0, url: tabUrl, origin: 'https://app.example', intent: 'signup', kinds: ['newPassword'], ts: Date.now() });
    sendToFrame.mockResolvedValue({ filled: true, account: 'bob' } as unknown as boolean);
    expect(await handleMessage({ type: 'fillGenerated', tabId: 42, password: 'Gen-erated-2!' }, extensionSender, deps))
      .toEqual({ ok: true, value: { filled: true } });
    expect(session.saveLogin).toHaveBeenCalledWith(expect.objectContaining({ username: 'bob', password: 'Gen-erated-2!' }));
  });
});

describe('router: the toolbar count comes only from asks the extension made anyway', () => {
  it('a page\'s own count (top frame only) and the popup\'s list report the number of logins', async () => {
    const { deps } = setup();
    const counts: Array<[number, string, number]> = [];
    deps.onLoginCount = (tabId, url, count) => counts.push([tabId, url, count]);
    await handleMessage({ type: 'pageLoginCount' }, contentSender(), deps);
    await handleMessage({ type: 'pageLoginCount' }, contentSender({ frameId: 4 }), deps);
    await handleMessage({ type: 'popupHome', tabId: 42 }, extensionSender, deps);
    expect(counts).toEqual([[42, tabUrl, 1], [42, tabUrl, 1]]);
  });
});

describe('router: the save card\'s choices', () => {
  const promptSender = {
    id: runtimeId, url: extensionOrigin + '/prompt.html', origin: extensionOrigin, frameId: 3, tab: { id: 42, url: tabUrl },
  };
  const draft = { site: 'app.example', url: tabUrl, username: 'alice', password: 'new-secret' };

  async function offerDraft(deps: RouterDeps, session: ReturnType<typeof fakeSession>) {
    session.findForSave.mockResolvedValue([
      { uuid: 'u-old', username: 'old@app.example', password: 'old-secret', title: 'Work' },
    ] as never);
    deps.pipeline.onLoginSubmitted(42, { url: tabUrl, username: 'alice', password: 'new-secret' });
    await deps.pipeline.onLoginSucceeded(42);
  }

  it('lists the site\'s logins to the save card only, never their passwords', async () => {
    const { deps, session } = setup();
    await offerDraft(deps, session);
    const reply = await handleMessage({ type: 'saveTargets' }, promptSender, deps);
    expect(reply).toEqual({ ok: true, value: [{ uuid: 'u-old', title: 'Work', username: 'old@app.example' }] });
    // The popup (or any other page) gets nothing.
    expect(await handleMessage({ type: 'saveTargets' }, { ...extensionSender, tab: { id: 42, url: tabUrl } }, deps))
      .toEqual({ ok: true, value: [] });
    // A page cannot ask at all.
    expect(await handleMessage({ type: 'saveTargets' }, contentSender(), deps)).toMatchObject({ ok: false });
  });

  it('updates only one of the site\'s own logins', async () => {
    const { deps, session } = setup();
    session.findForSave.mockResolvedValue([
      { uuid: 'u-old', username: 'old@app.example', password: 'old-secret', title: 'Work' },
    ] as never);
    expect(await handleMessage({ type: 'saveLogin', draft: { ...draft, updateUuid: 'u-elsewhere' }, title: 'T' },
      promptSender, deps)).toEqual({ ok: true, value: { saved: false } });
    expect(session.saveLogin).not.toHaveBeenCalled();
    expect(await handleMessage({ type: 'saveLogin', draft: { ...draft, updateUuid: 'u-old' }, title: 'Work' },
      promptSender, deps)).toEqual({ ok: true, value: { saved: true, undo: true } });
    expect(session.saveLogin).toHaveBeenCalledWith(expect.objectContaining({ uuid: 'u-old', password: 'new-secret' }));
  });

  it('undo puts a changed password back, once', async () => {
    const { deps, session } = setup();
    session.findForSave.mockResolvedValue([
      { uuid: 'u-old', username: 'old@app.example', password: 'old-secret', title: 'Work' },
    ] as never);
    await handleMessage({ type: 'saveLogin', draft: { ...draft, username: 'old@app.example', updateUuid: 'u-old' }, title: 'Work' },
      promptSender, deps);
    // Only the card itself can ask, and only in its own tab.
    for (const sender of [extensionSender, { ...extensionSender, tab: { id: 42, url: tabUrl } }, { ...promptSender, tab: { id: 7, url: tabUrl } }]) {
      expect(await handleMessage({ type: 'undoSave' }, sender, deps)).toEqual({ ok: true, value: { undone: false } });
    }
    expect(await handleMessage({ type: 'undoSave' }, contentSender(), deps)).toMatchObject({ ok: false });
    expect(await handleMessage({ type: 'undoSave' }, promptSender, deps)).toEqual({ ok: true, value: { undone: true } });
    expect(session.saveLogin).toHaveBeenLastCalledWith(expect.objectContaining({ uuid: 'u-old', username: 'old@app.example', password: 'old-secret' }));
    expect(session.deleteLogin).not.toHaveBeenCalled();
    expect(await handleMessage({ type: 'undoSave' }, promptSender, deps)).toEqual({ ok: true, value: { undone: false } });
  });

  it('undo takes only the login that was just saved out of the vault', async () => {
    const { deps, session } = setup();
    const other = { uuid: 'u-other', username: 'alice', password: 'new-secret', title: 'Same, but older' };
    session.findForSave.mockResolvedValue([other] as never);
    await handleMessage({ type: 'saveLogin', draft, title: 'App' }, promptSender, deps);
    session.findForSave.mockResolvedValue([other, { uuid: 'u-new', username: 'alice', password: 'new-secret', title: 'App' }] as never);
    expect(await handleMessage({ type: 'undoSave' }, promptSender, deps)).toEqual({ ok: true, value: { undone: true } });
    expect(session.deleteLogin).toHaveBeenCalledExactlyOnceWith('u-new');
  });

  it('undo changes nothing when it cannot tell which login it was, or the app says no', async () => {
    const { deps, session } = setup();
    await handleMessage({ type: 'saveLogin', draft, title: 'App' }, promptSender, deps);
    expect(await handleMessage({ type: 'undoSave' }, promptSender, deps)).toEqual({ ok: true, value: { undone: false } });
    expect(session.deleteLogin).not.toHaveBeenCalled();
    session.findForSave.mockResolvedValue([] as never);
    await handleMessage({ type: 'saveLogin', draft, title: 'App' }, promptSender, deps);
    session.findForSave.mockResolvedValue([{ uuid: 'u-new', username: 'alice', password: 'new-secret' }] as never);
    session.deleteLogin.mockResolvedValueOnce(false);
    expect(await handleMessage({ type: 'undoSave' }, promptSender, deps)).toEqual({ ok: true, value: { undone: false } });
  });

  it('an account for a login that has no username becomes its own login', async () => {
    // Qafl for desktop refuses to update a login with an empty username, so asking for that would lose the account.
    const { deps, session } = setup();
    session.findForSave.mockResolvedValue([{ uuid: 'u-bare', username: '', password: 'new-secret', title: 'App' }] as never);
    expect(await handleMessage({ type: 'saveLogin', draft: { ...draft, updateUuid: 'u-bare' }, title: 'App' }, promptSender, deps))
      .toEqual({ ok: true, value: { saved: true, undo: true } });
    expect(session.saveLogin).toHaveBeenCalledWith(expect.objectContaining({ uuid: undefined, username: 'alice' }));
  });
});

describe('router: a login found by search for another site', () => {
  const elsewhere: EntrySummary = { ...summary, uuid: 'u9', url: 'https://other.example/login', username: 'carol' };

  async function openMenu(deps: RouterDeps, token: string, frameId = 6, url = tabUrl) {
    const origin = new URL(url).origin;
    await handleMessage({ type: 'menuOpen', token, kind: 'password', url },
      contentSender({ frameId, url, origin, tab: { id: 42, url } }), deps);
  }

  it('is filled once the person confirmed it, and never pressed for them', async () => {
    const { deps, session, sendToFrame } = setup();
    session.summaryFor.mockImplementation(((uuid: string) => (uuid === 'u9' ? elsewhere : summary)) as never);
    session.entrySecrets.mockImplementation(async (uuid: string) => ({ uuid, username: 'carol', password: 'fixture-secret' }));
    await openMenu(deps, 'tok-other-1');
    expect(await handleMessage(
      { type: 'menuSelect', token: 'tok-other-1', uuid: 'u9', isTrusted: true, confirmed: true, otherSite: true }, menuSender, deps,
    )).toEqual({ ok: true });
    expect(sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 6, {
      type: 'fill', uuid: 'u9', username: 'carol', password: 'fixture-secret',
    });
  });

  it('is refused without the confirm, without the other-site mark, and on a page that is not secure', async () => {
    const { deps, session, sendToFrame } = setup();
    session.summaryFor.mockImplementation(((uuid: string) => (uuid === 'u9' ? elsewhere : summary)) as never);
    await openMenu(deps, 'tok-other-2');
    expect(await handleMessage(
      { type: 'menuSelect', token: 'tok-other-2', uuid: 'u9', isTrusted: true, otherSite: true }, menuSender, deps,
    )).toMatchObject({ ok: false });
    await openMenu(deps, 'tok-other-3');
    // Without the mark, a login for another site still never fills here.
    expect(await handleMessage(
      { type: 'menuSelect', token: 'tok-other-3', uuid: 'u9', isTrusted: true, confirmed: true }, menuSender, deps,
    )).toMatchObject({ ok: false });
    const plain = 'http://app.example/sign-in';
    await openMenu(deps, 'tok-other-4', 6, plain);
    expect(await handleMessage(
      { type: 'menuSelect', token: 'tok-other-4', uuid: 'u9', isTrusted: true, confirmed: true, otherSite: true },
      { ...menuSender, tab: { id: 42, url: plain } }, deps,
    )).toMatchObject({ ok: false });
    expect(sendToFrame).not.toHaveBeenCalled();
  });
});

describe('router passkey relay', () => {
  const publicKey = { challenge: 'AAECAwQFBgcICQoLDA0ODw', rpId: 'app.example', allowCredentials: [] };

  it('relays a top-frame request with the sender origin, never the message one', async () => {
    const { deps, session } = setup();
    const reply = await handleMessage(
      { type: 'passkey', action: 'passkeys-get', publicKey, origin: 'https://evil.example' }, contentSender(), deps);
    expect(reply).toEqual({ ok: true, value: { type: 'public-key', id: 'cred-1' } });
    expect(session.passkey).toHaveBeenCalledWith('passkeys-get', 'https://app.example', publicKey);
  });

  it('refuses subframes, extension pages, unknown actions and invalid keys', async () => {
    const { deps, session } = setup();
    const ask = (message: Record<string, unknown>, sender: Record<string, unknown>) =>
      handleMessage({ type: 'passkey', ...message }, sender, deps);
    expect(await ask({ action: 'passkeys-get', publicKey }, contentSender({ frameId: 3 })))
      .toMatchObject({ ok: false });
    expect(await ask({ action: 'passkeys-get', publicKey }, extensionSender)).toMatchObject({ ok: false });
    expect(await ask({ action: 'passkeys-delete', publicKey }, contentSender())).toMatchObject({ ok: false });
    expect(await ask({ action: 'passkeys-get', publicKey: { challenge: '' } }, contentSender()))
      .toMatchObject({ ok: false });
    expect(session.passkey).not.toHaveBeenCalled();
  });

  it('answers null when the desktop declines', async () => {
    const { deps, session } = setup();
    session.passkey.mockRejectedValueOnce(new Error('declined'));
    expect(await handleMessage({ type: 'passkey', action: 'passkeys-get', publicKey }, contentSender(), deps))
      .toEqual({ ok: true, value: null });
  });
});

describe('router security and lifecycle regressions', () => {
  it('menuOpen uses verified sender URL instead of message.url and validates kind', async () => {
    const { deps, session } = setup();
    // Invalid kind is rejected.
    expect(await handleMessage(
      { type: 'menuOpen', token: 'tok-bad-kind', kind: 'arbitrary', url: tabUrl },
      contentSender({ frameId: 2 }), deps,
    )).toMatchObject({ ok: false });

    // Spoofed message.url is ignored; menuLogins queries sender.url (tabUrl).
    expect(await handleMessage(
      { type: 'menuOpen', token: 'tok-spoof', kind: 'password', url: 'https://bank.example/login' },
      contentSender({ frameId: 2 }), deps,
    )).toEqual({ ok: true });
    await handleMessage({ type: 'menuLogins', token: 'tok-spoof' }, menuSender, deps);
    expect(session.siteLogins).toHaveBeenCalledWith(tabUrl);
  });

  it('menuSelect rejects an untrusted frame in the same tab (no ContentContext, not /menu.html)', async () => {
    const { deps, sendToFrame } = setup();
    await handleMessage({ type: 'menuOpen', token: 'tok-untrusted', kind: 'password', url: tabUrl }, contentSender(), deps);
    const untrustedFrame = {
      id: runtimeId, url: 'http://evil.example/frame', origin: 'null', frameId: 99, tab: { id: 42, url: tabUrl },
    };
    expect(await handleMessage(
      { type: 'menuSelect', token: 'tok-untrusted', uuid: 'u1', isTrusted: true },
      untrustedFrame, deps,
    )).toMatchObject({ ok: false });
    expect(sendToFrame).not.toHaveBeenCalled();
  });

  it('promptDone from top frame or /prompt.html clears the tab draft without prior menuOpen', async () => {
    const { deps } = setup();
    deps.pipeline.onLoginSubmitted(42, { url: tabUrl, username: 'alice', password: 'new-secret' });
    await deps.pipeline.onLoginSucceeded(42);
    expect(await deps.pipeline.getDraft(42)).toBeDefined();

    // A subframe cannot dismiss the save prompt.
    expect(await handleMessage({ type: 'promptDone', token: 'prompt-tok' }, contentSender({ frameId: 3 }), deps))
      .toMatchObject({ ok: false });
    expect(await deps.pipeline.getDraft(42)).toBeDefined();

    // Top frame clears the draft cleanly.
    expect(await handleMessage({ type: 'promptDone', token: 'prompt-tok' }, contentSender({ frameId: 0 }), deps))
      .toEqual({ ok: true });
    expect(await deps.pipeline.getDraft(42)).toBeUndefined();
  });

  it('pageLoginCount flags unavailable when vault is locked instead of reporting 0 to toolbar', async () => {
    const { deps, session } = setup();
    const counts: number[] = [];
    deps.onLoginCount = (_tabId, _url, count) => counts.push(count);
    session.siteLogins.mockRejectedValueOnce(new Error('Vault is locked'));
    expect(await handleMessage({ type: 'pageLoginCount' }, contentSender(), deps))
      .toEqual({ ok: true, value: { count: 0, unavailable: true } });
    expect(counts).toEqual([]);
  });

  it('openAndFill falls back to search when summaryFor is empty after worker restart', async () => {
    const { deps, session } = setup();
    session.summaryFor.mockReturnValueOnce(undefined as unknown as EntrySummary);
    deps.openTab = vi.fn(async () => 77);
    deps.autoSignIn = {
      allowed: vi.fn(async () => false),
      opened: vi.fn(async () => {}),
    } as unknown as RouterDeps['autoSignIn'];
    expect(await handleMessage({ type: 'openAndFill', uuid: 'u1' }, extensionSender, deps))
      .toEqual({ ok: true, value: { opened: true } });
    expect(session.search).toHaveBeenCalledWith('', 50);
    expect(deps.openTab).toHaveBeenCalledWith(tabUrl);
  });

  it('fieldsDetected warms the desktop session for the tab URL', async () => {
    const { deps, session } = setup();
    const warm = vi.fn(async () => unlockedState);
    (session as unknown as { warm?: typeof warm }).warm = warm;
    await handleMessage(
      { type: 'fieldsDetected', intent: 'login', kinds: ['username', 'password'] },
      contentSender(), deps,
    );
    expect(warm).toHaveBeenCalledWith(tabUrl);
  });
});

describe('router: an address that dresses up as a saved one', () => {
  const popupSender = { ...extensionSender, url: extensionOrigin + '/popup.html' };
  const menuPage = {
    id: runtimeId, url: extensionOrigin + '/menu.html', origin: extensionOrigin, frameId: 3, tab: { id: 42, url: tabUrl },
  };
  const found = { uuid: 'u1', title: 'Lumen Bank', site: 'lumen.example' };

  const ready = () => {
    const { deps, session } = setup();
    const lookAlike = vi.fn(async () => found);
    (session as unknown as { lookAlike: typeof lookAlike }).lookAlike = lookAlike;
    const right = new Set<string>();
    deps.rightSites = { has: async site => right.has(site), add: async site => { right.add(site); } };
    return { deps, lookAlike, right };
  };

  it('the popup asks about its tab, and "This is right" ends it for that site', async () => {
    const { deps, lookAlike, right } = ready();
    expect(await handleMessage({ type: 'lookAlike', tabId: 42 }, popupSender, deps)).toEqual({ ok: true, value: found });
    expect(lookAlike).toHaveBeenCalledWith(tabUrl);
    expect(await handleMessage({ type: 'siteIsRight', tabId: 42 }, popupSender, deps)).toEqual({ ok: true, value: {} });
    expect([...right]).toEqual(['app.example']);
    lookAlike.mockClear();
    expect(await handleMessage({ type: 'lookAlike', tabId: 42 }, popupSender, deps)).toEqual({ ok: true, value: null });
    expect(lookAlike).not.toHaveBeenCalled();
  });

  it('the menu asks with its token, never with an address of its own', async () => {
    const { deps, lookAlike } = ready();
    await handleMessage({ type: 'menuOpen', token: 'tok-look', kind: 'password' }, contentSender(), deps);
    expect(await handleMessage({ type: 'lookAlike', token: 'tok-look', url: 'https://other.example/' }, menuPage, deps))
      .toEqual({ ok: true, value: found });
    expect(lookAlike).toHaveBeenCalledWith(tabUrl);
    // Another tab's menu, a token nobody opened, or a tab named by the menu: no answer.
    lookAlike.mockClear();
    for (const [message, sender] of [
      [{ type: 'lookAlike', token: 'tok-look' }, { ...menuPage, tab: { id: 7, url: tabUrl } }],
      [{ type: 'lookAlike', token: 'tok-none' }, menuPage],
      [{ type: 'lookAlike', tabId: 42 }, menuPage],
    ] as const) {
      expect(await handleMessage(message, sender, deps)).toEqual({ ok: true, value: null });
    }
    expect(lookAlike).not.toHaveBeenCalled();
    expect(await handleMessage({ type: 'siteIsRight', token: 'tok-none' }, menuPage, deps)).toMatchObject({ ok: false });
  });

  it('a page cannot ask, so it never learns that another site is saved', async () => {
    const { deps, lookAlike } = ready();
    for (const type of ['lookAlike', 'siteIsRight']) {
      expect(await handleMessage({ type, tabId: 42 }, contentSender(), deps)).toMatchObject({ ok: false });
    }
    expect(lookAlike).not.toHaveBeenCalled();
  });
});
