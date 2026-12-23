import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { AutoSignIn, STEP_WINDOW_MS } from '../../src/background/autoSignIn';
import type { FillOutcome } from '../../src/background/fill';
import { Filler, FrameRegistry } from '../../src/background/fill';
import { SavePipeline } from '../../src/background/savePipeline';
import type { Session } from '../../src/background/session';
import { handleMessage } from '../../src/background/router';
import type { RouterDeps } from '../../src/background/router';
import type { EntrySummary, Settings } from '../../src/shared/contract';
import { DEFAULT_SETTINGS } from '../../src/shared/settings';

const step1 = 'https://login.example.com/identifier';
const step2 = 'https://login.example.com/password';
const otpPage = 'https://login.example.com/2fa';
const entry = { uuid: 'u1', hasTotp: true };

function setup(settings: Partial<Settings> = {}, outcomes: FillOutcome[] = []) {
  let now = 1_000_000;
  const fills: Array<{ frameId: number; kind: string; submit: boolean }> = [];
  const auto = new AutoSignIn({
    getSettings: async () => ({ ...DEFAULT_SETTINGS, ...settings }),
    fillFrame: async (_tab, frameId, _url, _uuid, kind, submit) => {
      fills.push({ frameId, kind, submit });
      return outcomes.shift() ?? { filled: true, submitted: kind === 'otp' ? 'otp' : 'password' };
    },
    now: () => now,
  });
  return { auto, fills, advance: (ms: number) => { now += ms; } };
}

const loginFrame = (url = step2) => ({ frameId: 0, url, intent: 'login' as const, kinds: ['password' as const] });
const otpFrame = { frameId: 0, url: otpPage, intent: 'otp' as const, kinds: ['otp' as const] };

describe('Sign in automatically: when it may press', () => {
  it('is on by default, on https', async () => {
    const { auto } = setup();
    expect(await auto.allowed(step1, {})).toBe(true);
    expect(await auto.allowed('http://login.example.com/', {})).toBe(false);
    expect(await auto.allowed('http://localhost:8080/login', {})).toBe(true);
  });

  it('respects the switch, the per-site list and the item\'s own "never auto-submit"', async () => {
    expect(await setup({ autoSignIn: false }).auto.allowed(step1, {})).toBe(false);
    expect(await setup({ autoSignInOffSites: ['example.com'] }).auto.allowed(step1, {})).toBe(false);
    expect(await setup({ autoSignInOffSites: ['login.example.com'] }).auto.allowed(step1, {})).toBe(false);
    expect(await setup({ autoSignInOffSites: ['other.example'] }).auto.allowed(step1, {})).toBe(true);
    expect(await setup().auto.allowed(step1, { skipAutoSubmit: true })).toBe(false);
    expect(await setup().auto.allowed(step1, undefined)).toBe(false);
  });
});

describe('Sign in automatically: one pick, every step', () => {
  it('identifier → password → one-time code, each pressed once', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' });
    await auto.fieldsDetected(7, loginFrame());
    expect(fills).toEqual([{ frameId: 0, kind: 'login', submit: true }]);
    await auto.fieldsDetected(7, otpFrame);
    expect(fills[1]).toEqual({ frameId: 0, kind: 'otp', submit: true });
    expect(await auto.active(7)).toBeUndefined();
  });

  it('never starts on a page load without a pick', async () => {
    const { auto, fills } = setup();
    expect(await auto.fieldsDetected(7, loginFrame())).toBeUndefined();
    expect(fills).toEqual([]);
  });

  it('an embedded frame of another site does not end the run', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' });
    await auto.fieldsDetected(7, { ...loginFrame('https://chat.example.net/login'), frameId: 4 });
    expect(fills).toEqual([]);
    await auto.fieldsDetected(7, loginFrame());
    expect(fills).toEqual([{ frameId: 0, kind: 'login', submit: true }]);
  });

  it('never retries a password: the password step coming back ends it', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' });
    await auto.fieldsDetected(7, loginFrame());
    await auto.fieldsDetected(7, loginFrame());
    expect(fills).toHaveLength(1);
    expect(await auto.active(7)).toBeUndefined();
  });

  it('a one-page sign-in that comes back with an error is not submitted again', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step2, { uuid: 'u1', hasTotp: false }, { filled: true, submitted: 'password' });
    await auto.fieldsDetected(7, loginFrame());
    expect(fills).toHaveLength(0);
  });

  it('two reports of the same step press only once', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' });
    await Promise.all([auto.fieldsDetected(7, loginFrame()), auto.fieldsDetected(7, loginFrame())]);
    expect(fills).toHaveLength(1);
  });

  it('stops when the page reports a failed sign-in', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' });
    await auto.failed(7);
    await auto.fieldsDetected(7, loginFrame());
    expect(fills).toEqual([]);
  });

  it('stops when the content script would not press (CAPTCHA, unknown page)', async () => {
    const { auto } = setup();
    await auto.picked(7, step1, entry, { filled: true, stop: 'captcha' });
    expect(await auto.active(7)).toBeUndefined();
  });

  it('stops on a sign-up or password-change step, another site, or after a minute', async () => {
    let t = setup();
    await t.auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' });
    await t.auto.fieldsDetected(7, { frameId: 0, url: step2, intent: 'signup', kinds: ['newPassword'] });
    expect(await t.auto.active(7)).toBeUndefined();

    t = setup();
    await t.auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' });
    await t.auto.fieldsDetected(7, loginFrame('https://evil.example.net/password'));
    expect(t.fills).toEqual([]);

    t = setup();
    await t.auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' });
    t.advance(STEP_WINDOW_MS + 1);
    await t.auto.fieldsDetected(7, loginFrame());
    expect(t.fills).toEqual([]);
  });

  it('a code step is filled only when the item has a code', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step1, { uuid: 'u1', hasTotp: false }, { filled: true, submitted: 'identifier' });
    await auto.fieldsDetected(7, loginFrame());
    await auto.fieldsDetected(7, otpFrame);
    expect(fills).toHaveLength(1);
  });
});

// Before this fix, a page that showed its next step (a code box) before the
// background had recorded the press saw that step ignored for good: the
// sign-in stopped at the code (seen on the QNB fixture in CI).
describe('Sign in automatically: the "100% right account" rule', () => {
  const picked = { uuid: 'u1', hasTotp: true, username: 'shefo.home@example.com' };

  it('step two that names the picked account is filled with that item', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step1, picked, { filled: true, submitted: 'identifier' });
    await auto.fieldsDetected(7, { ...loginFrame(), account: 'Shefo.Home@example.com' });
    expect(fills).toEqual([{ frameId: 0, kind: 'login', submit: true }]);
  });

  it('step two that names another account is never filled, and the run ends', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step1, picked, { filled: true, submitted: 'identifier' });
    expect(await auto.fieldsDetected(7, { ...loginFrame(), account: 'shefo.work@example.com' })).toBeUndefined();
    expect(fills).toEqual([]);
    expect(await auto.active(7)).toBeUndefined();
    // Even when the page then shows the right account, nothing restarts.
    await auto.fieldsDetected(7, { ...loginFrame(), account: 'shefo.home@example.com' });
    expect(fills).toEqual([]);
  });

  it('a code step that names another account is never filled', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step2, picked, { filled: true, submitted: 'password' });
    await auto.fieldsDetected(7, { ...otpFrame, account: 'someone.else@example.com' });
    expect(fills).toEqual([]);
  });

  it('a password step that comes back with a code box is a wrong password, not a code step', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step2, picked, { filled: true, submitted: 'password' });
    await auto.fieldsDetected(7, { frameId: 0, url: step2, intent: 'login', kinds: ['password', 'otp'] });
    expect(fills).toEqual([]);
    expect(await auto.active(7)).toBeUndefined();
  });

  it('a code box reported without a code form intent still counts as the code step', async () => {
    const { auto, fills } = setup();
    await auto.picked(7, step2, picked, { filled: true, submitted: 'password' });
    await auto.fieldsDetected(7, { frameId: 0, url: otpPage, intent: 'login', kinds: ['otp'] });
    expect(fills).toEqual([{ frameId: 0, kind: 'otp', submit: true }]);
  });
});

describe('Sign in automatically: a next step that shows up before the press is recorded', () => {
  const flush = () => new Promise(resolve => setTimeout(resolve, 0));

  it('the code step reported early is filled once the press is recorded', async () => {
    const { auto, fills, advance } = setup();
    const startedAt = 1_000_000;
    advance(200);
    await auto.fieldsDetected(7, otpFrame);
    expect(fills).toEqual([]);
    await auto.picked(7, step2, entry, { filled: true, submitted: 'password' }, startedAt);
    await flush();
    expect(fills).toEqual([{ frameId: 0, kind: 'otp', submit: true }]);
  });

  it('the password step reported early after the identifier press is filled once', async () => {
    const { auto, fills, advance } = setup();
    const startedAt = 1_000_000;
    advance(150);
    await auto.fieldsDetected(7, loginFrame());
    await auto.picked(7, step1, entry, { filled: true, submitted: 'identifier' }, startedAt);
    await flush();
    expect(fills).toEqual([{ frameId: 0, kind: 'login', submit: true }]);
    // The same report again changes nothing: the step was claimed.
    await auto.fieldsDetected(7, loginFrame());
    expect(fills).toHaveLength(1);
  });

  it('a report from before the fill started is never replayed', async () => {
    const { auto, fills, advance } = setup();
    await auto.fieldsDetected(7, otpFrame);
    advance(500);
    await auto.picked(7, step2, entry, { filled: true, submitted: 'password' }, 1_000_400);
    await flush();
    expect(fills).toEqual([]);
  });
});

// Before this change the setting existed but nothing used it: a pick only filled.
describe('Sign in automatically through the router', () => {
  const runtimeId = 'qafl-test';
  const summary: EntrySummary = {
    uuid: 'u1', title: 'Example', username: 'alice', url: step1, group: '', database: 'Vault',
    hasTotp: false, hasPasskey: false, favorite: false, expired: false,
  };
  const content = (url: string) => ({
    id: runtimeId, url, origin: 'https://login.example.com', frameId: 0,
    documentId: 'doc', documentLifecycle: 'active', tab: { id: 42, url },
  });

  beforeEach(() => vi.stubGlobal('chrome', { runtime: { id: runtimeId } }));
  afterEach(() => vi.unstubAllGlobals());

  function routerSetup(settings: Partial<Settings> = {}) {
    const session = {
      clipboardClearSeconds: 30,
      siteLogins: vi.fn(async () => [summary]),
      summaryFor: vi.fn(() => summary),
      offeredUrls: vi.fn((): string[] => []),
      entrySecrets: vi.fn(async () => ({ uuid: 'u1', username: 'alice', password: 'fixture-secret' })),
      findForSave: vi.fn(async () => []),
    };
    const frames = new FrameRegistry();
    const sent: Array<Record<string, unknown>> = [];
    const replies: unknown[] = [{ filled: true, submitted: 'identifier' }, { filled: true, submitted: 'password' }];
    const sendToFrame = vi.fn(async (_t: number, _f: number, message: unknown) => {
      sent.push(message as Record<string, unknown>);
      return replies.shift() ?? true;
    });
    const filler = new Filler({ session: session as unknown as Session, frames, getTab: async () => ({ url: step1 }), sendToFrame });
    const getSettings = async () => ({ ...DEFAULT_SETTINGS, ...settings });
    const deps: RouterDeps = {
      session: session as unknown as Session, filler, frames,
      pipeline: new SavePipeline({
        session: session as unknown as Session, getSettings,
        storage: { get: async () => ({}), set: async () => {}, remove: async () => {} },
        sendToTopFrame: async () => true,
      }),
      getSettings, setSettings: async () => DEFAULT_SETTINGS, getTab: async () => ({ url: step1 }),
      clipboardTarget: 'background', writeViaOffscreen: async () => true, writeDirect: async () => {},
      armBackgroundClear: () => {}, armOffscreen: async () => true,
      autoSignIn: new AutoSignIn({
        getSettings,
        fillFrame: (tabId, frameId, url, uuid, kind, submit) => filler.fillFrameDetailed(tabId, frameId, url, uuid, kind, submit),
      }),
    };
    return { deps, sent };
  }

  it('a pick fills and asks the page to press Next, then fills and submits the password step', async () => {
    const { deps, sent } = routerSetup();
    await handleMessage({ type: 'menuOpen', token: 't1', kind: 'username', url: step1 }, content(step1), deps);
    await handleMessage({ type: 'menuSelect', token: 't1', uuid: 'u1', isTrusted: true }, content(step1), deps);
    expect(sent[0]).toMatchObject({ type: 'fill', uuid: 'u1', submit: true });
    await handleMessage({ type: 'fieldsDetected', intent: 'login', kinds: ['password'] }, content(step2), deps);
    expect(sent[1]).toMatchObject({ type: 'fill', uuid: 'u1', password: 'fixture-secret', submit: true });
  });

  it('with the switch off a pick only fills, and the next step is left alone', async () => {
    const { deps, sent } = routerSetup({ autoSignIn: false });
    await handleMessage({ type: 'menuOpen', token: 't2', kind: 'username', url: step1 }, content(step1), deps);
    await handleMessage({ type: 'menuSelect', token: 't2', uuid: 'u1', isTrusted: true }, content(step1), deps);
    expect(sent[0].submit).toBeUndefined();
    await handleMessage({ type: 'fieldsDetected', intent: 'login', kinds: ['password'] }, content(step2), deps);
    expect(sent).toHaveLength(1);
  });

  describe('Open and fill', () => {
    const popup = {
      id: runtimeId, url: `chrome-extension://${runtimeId}/popup.html`, origin: `chrome-extension://${runtimeId}`,
    };

    function withTabs(settings: Partial<Settings> = {}) {
      const setupResult = routerSetup(settings);
      const opened: string[] = [];
      setupResult.deps.openTab = async url => {
        opened.push(url);
        return 42;
      };
      return { ...setupResult, opened };
    }

    it('opens the item\'s site, then fills and signs in on each step as it appears', async () => {
      const { deps, sent, opened } = withTabs();
      expect(await handleMessage({ type: 'openAndFill', uuid: 'u1' }, popup, deps)).toEqual({ ok: true, value: { opened: true } });
      expect(opened).toEqual([step1]);
      // Nothing is filled before the site shows its sign-in.
      expect(sent).toHaveLength(0);
      await handleMessage({ type: 'fieldsDetected', intent: 'identifierFirst', kinds: ['username'] }, content(step1), deps);
      expect(sent[0]).toMatchObject({ type: 'fill', uuid: 'u1', submit: true });
      await handleMessage({ type: 'fieldsDetected', intent: 'login', kinds: ['password'] }, content(step2), deps);
      expect(sent[1]).toMatchObject({ type: 'fill', uuid: 'u1', password: 'fixture-secret', submit: true });
      // A third report changes nothing.
      await handleMessage({ type: 'fieldsDetected', intent: 'login', kinds: ['password'] }, content(step2), deps);
      expect(sent).toHaveLength(2);
    });

    it('with Sign in automatically off it fills the first step only and presses nothing', async () => {
      const { deps, sent } = withTabs({ autoSignIn: false });
      await handleMessage({ type: 'openAndFill', uuid: 'u1' }, popup, deps);
      await handleMessage({ type: 'fieldsDetected', intent: 'identifierFirst', kinds: ['username'] }, content(step1), deps);
      expect(sent).toHaveLength(1);
      expect(sent[0].submit).toBeUndefined();
      await handleMessage({ type: 'fieldsDetected', intent: 'login', kinds: ['password'] }, content(step2), deps);
      expect(sent).toHaveLength(1);
    });

    it('fills nothing on another site, and refuses items whose address is not a web page', async () => {
      const { deps, sent, opened } = withTabs();
      await handleMessage({ type: 'openAndFill', uuid: 'u1' }, popup, deps);
      const elsewhere = 'https://evil.example/login';
      await handleMessage({ type: 'fieldsDetected', intent: 'login', kinds: ['password'] },
        { ...content(elsewhere), origin: 'https://evil.example' }, deps);
      expect(sent).toHaveLength(0);
      const session = deps.session as unknown as { summaryFor: ReturnType<typeof vi.fn> };
      session.summaryFor.mockReturnValue({ ...summary, url: 'javascript:alert(1)' });
      expect(await handleMessage({ type: 'openAndFill', uuid: 'u1' }, popup, deps)).toEqual({ ok: true, value: { opened: false } });
      expect(opened).toHaveLength(1);
    });

    it('is a popup request only: a page cannot ask for it', async () => {
      const { deps, opened } = withTabs();
      expect(await handleMessage({ type: 'openAndFill', uuid: 'u1' }, content(step1), deps)).toMatchObject({ ok: false });
      expect(opened).toHaveLength(0);
    });

    it('enforces the right-account check on Open and fill step 1 as well', async () => {
      const { auto, fills } = setup();
      await auto.opened(7, step1, { uuid: 'u1', hasTotp: false, username: 'alice@example.com' }, true);
      expect(await auto.fieldsDetected(7, { ...loginFrame(step1), account: 'bob@example.com' })).toBeUndefined();
      expect(fills).toEqual([]);
      expect(await auto.active(7)).toBeUndefined();
    });

    it('clears the run cleanly if fillFrame throws on the password step', async () => {
      const auto = new AutoSignIn({
        getSettings: async () => DEFAULT_SETTINGS,
        fillFrame: async () => { throw new Error('Tab closed'); },
      });
      await auto.picked(7, step1, { uuid: 'u1', hasTotp: true }, { filled: true, submitted: 'identifier' });
      await expect(auto.fieldsDetected(7, loginFrame())).rejects.toThrow('Tab closed');
      expect(await auto.active(7)).toBeUndefined();
    });
  });
});
