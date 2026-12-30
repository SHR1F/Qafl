import { describe, expect, it, vi } from 'vitest';
import { SavePipeline, WAIT_TTL_MS } from '../../src/background/savePipeline';
import type { SessionStorageLike } from '../../src/background/savePipeline';
import type { SaveDraft, Settings } from '../../src/shared/contract';
import { DEFAULT_SETTINGS } from '../../src/shared/settings';
import type { Session } from '../../src/background/session';

function fakeStorage(): SessionStorageLike & { data: Map<string, unknown> } {
  const data = new Map<string, unknown>();
  return {
    data,
    get: async key => ({ [key]: data.get(key) }),
    set: async items => {
      for (const [key, value] of Object.entries(items)) data.set(key, value);
    },
    remove: async key => {
      data.delete(key);
    },
  };
}

interface Candidate {
  uuid: string;
  username: string;
  password: string;
}

function setup(options: {
  existing?: Candidate[];
  settings?: Settings;
  now?: () => number;
} = {}) {
  const storage = fakeStorage();
  const sent: Array<{ tabId: number; draft: SaveDraft }> = [];
  const withdrawn: number[] = [];
  let current = options.now?.() ?? 1_000_000;
  const pipeline = new SavePipeline({
    session: {
      findForSave: vi.fn(async () => options.existing ?? []),
    } as unknown as Session,
    getSettings: async () => options.settings ?? DEFAULT_SETTINGS,
    storage,
    sendToTopFrame: async (tabId, draft) => {
      sent.push({ tabId, draft });
    },
    withdraw: async tabId => {
      withdrawn.push(tabId);
    },
    now: () => current,
  });
  return {
    pipeline, storage, sent, withdrawn,
    advance: (ms: number) => {
      current += ms;
    },
  };
}

const signIn = 'https://shop.example.co.uk/sign-in';

describe('save pipeline', () => {
  it('offers a save after loginSucceeded', async () => {
    const { pipeline, sent, storage } = setup();
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent).toEqual([{
      tabId: 42,
      draft: { site: 'example.co.uk', url: signIn, username: 'alice', password: 'new-secret' },
    }]);
    expect(await pipeline.getDraft(42)).toEqual(sent[0].draft);
    expect(storage.data.has('draft:42')).toBe(true);
  });

  it('offers a save on navigation within 10 s with no failure', async () => {
    const { pipeline, sent, advance } = setup();
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    advance(9_000);
    await pipeline.onNavigation(42);
    expect(sent).toHaveLength(1);
  });

  it('does not offer after a failed login, even on navigation', async () => {
    const { pipeline, sent, advance } = setup();
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'wrong' });
    pipeline.onLoginFailed(42);
    advance(1_000);
    await pipeline.onNavigation(42);
    await pipeline.onLoginSucceeded(42);
    expect(sent).toEqual([]);
  });

  it('does not offer on a navigation after the 10 s window', async () => {
    const { pipeline, sent, advance } = setup();
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    advance(11_000);
    await pipeline.onNavigation(42);
    expect(sent).toEqual([]);
  });

  it('never offers for never-save sites', async () => {
    const { pipeline, sent } = setup({
      settings: { ...DEFAULT_SETTINGS, neverSaveSites: ['example.co.uk'] },
    });
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent).toEqual([]);
  });

  it('never offers when offerToSave is off', async () => {
    const { pipeline, sent } = setup({
      settings: { ...DEFAULT_SETTINGS, offerToSave: false },
    });
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent).toEqual([]);
  });

  it('does not offer when the exact login already exists', async () => {
    const { pipeline, sent } = setup({
      existing: [{ uuid: 'u1', username: 'alice', password: 'new-secret' }],
    });
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent).toEqual([]);
  });

  it('sets updateUuid when the username exists with another password', async () => {
    const { pipeline, sent } = setup({
      existing: [{ uuid: 'u1', username: 'alice', password: 'old-secret' }],
    });
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent[0].draft).toMatchObject({ username: 'alice', updateUuid: 'u1' });
  });

  it('completes a generated password kept before the account was typed', async () => {
    const { pipeline, sent } = setup({
      existing: [{ uuid: 'u-new', username: '', password: 'gen-secret' }, { uuid: 'u1', username: 'bob', password: 'other' }],
    });
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'gen-secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent[0].draft).toMatchObject({ username: 'alice', updateUuid: 'u-new' });
  });

  it('uses the remembered identifier (2 min, same site) on a password-only step', async () => {
    const { pipeline, sent, advance } = setup();
    pipeline.onIdentifierEntered(42, { url: 'https://shop.example.co.uk/start', username: 'alice' });
    advance(30_000);
    pipeline.onLoginSubmitted(42, { url: signIn, username: '', password: 'new-secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent[0].draft.username).toBe('alice');
  });

  it('does not reuse an identifier from another site or after expiry', async () => {
    const { pipeline, sent, advance } = setup();
    pipeline.onIdentifierEntered(42, { url: 'https://other.example/start', username: 'mallory' });
    pipeline.onLoginSubmitted(42, { url: signIn, username: '', password: 'new-secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent[0].draft.username).toBe('');

    const second = setup();
    second.pipeline.onIdentifierEntered(42, { url: signIn, username: 'alice' });
    second.advance(121_000);
    second.pipeline.onLoginSubmitted(42, { url: signIn, username: '', password: 'new-secret' });
    await second.pipeline.onLoginSucceeded(42);
    expect(second.sent[0].draft.username).toBe('');
  });

  it('expires stored drafts after 2 minutes', async () => {
    const { pipeline, advance } = setup();
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    await pipeline.onLoginSucceeded(42);
    advance(119_000);
    expect(await pipeline.getDraft(42)).toBeDefined();
    advance(2_000);
    expect(await pipeline.getDraft(42)).toBeUndefined();
  });

  it('draft survives via session storage independently of pipeline memory', async () => {
    const first = setup();
    first.pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    await first.pipeline.onLoginSucceeded(42);
    // A fresh pipeline over the same storage (service worker restart) still sees it.
    const restarted = new SavePipeline({
      session: { findForSave: async () => [] } as unknown as Session,
      getSettings: async () => DEFAULT_SETTINGS,
      storage: first.storage,
      sendToTopFrame: async () => {},
      now: () => 1_060_000,
    });
    expect(await restarted.getDraft(42)).toMatchObject({ username: 'alice' });
  });

  it('delivers draft on onTabComplete when sendToTopFrame failed during navigation loading', async () => {
    const storage = fakeStorage();
    let failFirst = true;
    const delivered: SaveDraft[] = [];
    const pipeline = new SavePipeline({
      session: { findForSave: vi.fn(async () => []) } as unknown as Session,
      getSettings: async () => DEFAULT_SETTINGS,
      storage,
      sendToTopFrame: async (_tabId, draft) => {
        if (failFirst) {
          failFirst = false;
          throw new Error('Receiving end does not exist');
        }
        delivered.push(draft);
      },
      now: () => 1_000_000,
    });
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret' });
    await pipeline.onNavigation(42);
    expect(delivered).toEqual([]);
    await pipeline.onTabComplete(42);
    expect(delivered).toHaveLength(1);
    expect(delivered[0].username).toBe('alice');
    // Calling onTabComplete a second time does not re-show an already delivered draft.
    await pipeline.onTabComplete(42);
    expect(delivered).toHaveLength(1);
  });

  it('treats the same account in other letters or with spaces as already saved', async () => {
    const { pipeline, sent } = setup({
      existing: [{ uuid: 'u1', username: 'Alice@Mail.example', password: 'secret' }],
    });
    pipeline.onLoginSubmitted(42, { url: signIn, username: ' alice@mail.example', password: 'secret' });
    await pipeline.onLoginSucceeded(42);
    expect(sent).toEqual([]);

    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice@mail.example ', password: 'changed' });
    await pipeline.onLoginSucceeded(42);
    expect(sent[0].draft).toMatchObject({ updateUuid: 'u1', username: 'Alice@Mail.example', password: 'changed' });
  });

  describe('the page after the sign-in is the sign-in form again', () => {
    const form = { url: signIn, intent: 'login' as const, kinds: ['username' as const, 'password' as const] };
    const submit = (pipeline: SavePipeline, intent: 'login' | 'signup' | 'changePassword' = 'login') =>
      pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'typo', intent });

    it('withdraws the draft, the shown prompt included', async () => {
      const { pipeline, withdrawn } = setup();
      submit(pipeline);
      await pipeline.onNavigation(42);
      expect(await pipeline.getDraft(42)).toBeDefined();
      await pipeline.onPageFields(42, form);
      expect(await pipeline.getDraft(42)).toBeUndefined();
      expect(withdrawn).toEqual([42]);
    });

    it('offers nothing when the form is back before the vault answered', async () => {
      const { pipeline, sent } = setup();
      submit(pipeline);
      const offered = pipeline.onNavigation(42);
      await pipeline.onPageFields(42, form);
      await offered;
      expect(sent).toEqual([]);
      expect(await pipeline.getDraft(42)).toBeUndefined();
    });

    it('keeps the draft after signing up or changing a password, on another site and for a code step', async () => {
      for (const intent of ['signup', 'changePassword'] as const) {
        const { pipeline } = setup();
        submit(pipeline, intent);
        await pipeline.onNavigation(42);
        await pipeline.onPageFields(42, form);
        expect(await pipeline.getDraft(42)).toBeDefined();
      }
      const { pipeline } = setup();
      submit(pipeline);
      await pipeline.onNavigation(42);
      await pipeline.onPageFields(42, { ...form, url: 'https://other.example/login' });
      await pipeline.onPageFields(42, { url: signIn, intent: 'otp', kinds: ['otp'] });
      expect(await pipeline.getDraft(42)).toBeDefined();
    });

    it('keeps a draft the page itself confirmed', async () => {
      const { pipeline } = setup();
      submit(pipeline);
      await pipeline.onLoginSucceeded(42);
      await pipeline.onPageFields(42, form);
      expect(await pipeline.getDraft(42)).toBeDefined();
    });
  });
});

describe('a sign-in while the vault is locked', () => {
  function lockedSetup(existing: Candidate[] = []) {
    const storage = fakeStorage();
    const sent: Array<{ tabId: number; draft: SaveDraft }> = [];
    let now = 1_000_000;
    let locked = true;
    const tab = { url: signIn as string | undefined };
    const make = () => new SavePipeline({
      session: {
        findForSave: async () => {
          if (locked) throw new Error('Vault is locked');
          return existing;
        },
        getState: () => ({ connection: { kind: locked ? 'locked' : 'unlocked' } }),
      } as unknown as Session,
      getSettings: async () => DEFAULT_SETTINGS,
      storage,
      sendToTopFrame: async (tabId, draft) => { sent.push({ tabId, draft }); },
      withdraw: async () => {},
      tabUrl: async () => tab.url,
      now: () => now,
    });
    const signedIn = async (pipeline = make()) => {
      pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'new-secret', intent: 'login' });
      await pipeline.onLoginSucceeded(42);
      return pipeline;
    };
    return { storage, sent, tab, make, signedIn, advance: (ms: number) => { now += ms; }, open: () => { locked = false; } };
  }

  it('waits without a word, and is offered when the vault opens, also after the worker restarts', async () => {
    const world = lockedSetup();
    await world.signedIn();
    expect(world.sent).toHaveLength(0);
    world.open();
    await world.make().onUnlocked();
    expect(world.sent).toEqual([{ tabId: 42, draft: { site: 'example.co.uk', url: signIn, username: 'alice', password: 'new-secret' } }]);
    // Nothing of it stays behind, and it is offered once.
    const twice = lockedSetup();
    const pipeline = await twice.signedIn();
    twice.open();
    await Promise.all([pipeline.onUnlocked(), pipeline.onUnlocked(), pipeline.onTabComplete(42)]);
    expect(twice.sent).toHaveLength(1);
    expect(world.storage.data.has('waitingSaves')).toBe(false);
    await world.make().onUnlocked();
    expect(world.sent).toHaveLength(1);
  });

  it('is dropped without a word when it was saved all along', async () => {
    const world = lockedSetup([{ uuid: 'u1', username: 'alice', password: 'new-secret' }]);
    const pipeline = await world.signedIn();
    world.open();
    await pipeline.onUnlocked();
    expect(world.sent).toHaveLength(0);
    expect(world.storage.data.has('waitingSaves')).toBe(false);
  });

  it('is forgotten after ten minutes, and with its tab', async () => {
    const late = lockedSetup();
    const pipeline = await late.signedIn();
    late.advance(WAIT_TTL_MS + 1);
    late.open();
    await pipeline.onUnlocked();
    expect(late.sent).toHaveLength(0);

    const closed = lockedSetup();
    const other = await closed.signedIn();
    await other.forgetTab(42);
    expect(closed.storage.data.has('waitingSaves')).toBe(false);
  });

  it('does not ask over another site: it waits for the way back', async () => {
    const world = lockedSetup();
    const pipeline = await world.signedIn();
    world.tab.url = 'https://news.example.net/';
    world.open();
    await pipeline.onUnlocked();
    expect(world.sent).toHaveLength(0);
    world.tab.url = 'https://www.example.co.uk/account';
    await pipeline.onTabComplete(42);
    expect(world.sent).toHaveLength(1);
  });

  it('is dropped when the page asks for the password again', async () => {
    const world = lockedSetup();
    const pipeline = world.make();
    pipeline.onLoginSubmitted(42, { url: signIn, username: 'alice', password: 'wrong', intent: 'login' });
    await pipeline.onNavigation(42);
    await pipeline.onPageFields(42, { url: signIn, intent: 'login', kinds: ['username', 'password'] });
    world.open();
    await pipeline.onUnlocked();
    expect(world.sent).toHaveLength(0);
  });

  it('a card that could not save keeps its draft for as long', async () => {
    const world = lockedSetup();
    world.open();
    const pipeline = await world.signedIn();
    await pipeline.holdDraft(42);
    world.advance(WAIT_TTL_MS - 1000);
    expect(await pipeline.getDraft(42)).toBeTruthy();
    world.advance(2000);
    expect(await pipeline.getDraft(42)).toBeUndefined();
  });
});

