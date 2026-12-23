import { describe, expect, it, vi } from 'vitest';
import { crossOriginAllowed, Filler, FrameRegistry, siteMatches } from '../../src/background/fill';
import type { Session } from '../../src/background/session';
import type { EntrySummary } from '../../src/shared/contract';

const summary: EntrySummary = {
  uuid: 'u1', title: 'Example', username: 'alice', url: 'https://app.example/sign-in',
  group: '', database: '', hasTotp: true, hasPasskey: false, favorite: false, expired: false,
};

function setup(tabUrl = 'https://app.example/sign-in') {
  const sendToFrame = vi.fn(async (_tabId: number, _frameId: number, _message: unknown) => true);
  const entrySecrets = vi.fn(async (uuid: string, fields: string[]) => ({
    uuid,
    username: fields.includes('username') ? 'alice' : undefined,
    password: fields.includes('password') ? 'fixture-secret' : undefined,
    totp: fields.includes('totp') ? '654321' : undefined,
  }));
  const session = {
    summaryFor: vi.fn(() => summary),
    offeredUrls: vi.fn((): string[] => []),
    siteLogins: vi.fn(async () => [summary]),
    entrySecrets,
  } as unknown as Session;
  const frames = new FrameRegistry();
  const filler = new Filler({
    session,
    frames,
    getTab: async () => ({ url: tabUrl }),
    sendToFrame,
  });
  return { filler, frames, sendToFrame, entrySecrets, session };
}

describe('siteMatches (URL check before sending secrets)', () => {
  it.each([
    ['https://app.example/sign-in', 'https://www.app.example/other', true],
    ['https://example.co.uk/login', 'https://shop.example.co.uk/account', true],
    ['https://alice.github.io/login', 'https://bob.github.io/login', false],
    ['https://alice.github.io/login', 'https://alice.github.io/other', true],
    ['https://example.com/login', 'https://example.com.evil.com/login', false],
    ['https://example.com/login', 'https://phishing-example.com/login', false],
    ['https://example.com:8443/login', 'https://example.com/login', true],
    ['http://localhost:3000/login', 'http://localhost:3000/app', true],
    ['http://localhost:3000/login', 'http://localhost:8080/app', false],
    ['http://127.0.0.1:3000/login', 'http://127.0.0.1:8080/app', false],
    ['https://example.com/login', 'https://other-example.com/login', false],
    ['', 'https://example.com/login', false],
  ] as const)('siteMatches(%j, %j) === %s', (entry, tab, expected) => {
    expect(siteMatches(entry, tab)).toBe(expected);
  });
});

describe('crossOriginAllowed (ported frame URL check)', () => {
  it('allows same-origin frames', () => {
    expect(crossOriginAllowed('http://localhost:3000/a', 'http://localhost:3000/b')).toBe(true);
    expect(crossOriginAllowed('https://app.example/a', 'https://app.example/b')).toBe(true);
  });

  it('requires https for cross-origin frames', () => {
    expect(crossOriginAllowed('https://auth.example/a', 'https://app.example/b')).toBe(true);
    expect(crossOriginAllowed('http://auth.example/a', 'https://app.example/b')).toBe(false);
  });
});

describe('fillTab', () => {
  it('sends fill only to the frame that reported login intent', async () => {
    const { filler, frames, sendToFrame } = setup();
    frames.record({
      tabId: 42, frameId: 3, url: 'https://app.example/auth-frame', origin: 'https://app.example',
      intent: 'login', kinds: ['username', 'password'], ts: 1,
    });
    // A same-tab frame without a login report stays behind the reported one.
    frames.record({
      tabId: 42, frameId: 5, url: 'https://app.example/widgets', origin: 'https://app.example',
      intent: 'otp', kinds: ['otp'], ts: 2,
    });
    expect(await filler.fillTab(42, 'u1', 'login')).toBe(true);
    expect(sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 3, {
      type: 'fill', uuid: 'u1', username: 'alice', password: 'fixture-secret',
    });
  });

  it('falls back to the top frame when nothing was reported', async () => {
    const { filler, sendToFrame } = setup();
    expect(await filler.fillTab(42, 'u1', 'login')).toBe(true);
    expect(sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 0, expect.objectContaining({ type: 'fill' }));
  });

  it('fills an item with an additional address where the desktop listed it, and nowhere else', async () => {
    // Its summary names only the first address (app.example).
    const { filler, session, sendToFrame } = setup('https://second.example/sign-in');
    vi.mocked(session.offeredUrls).mockReturnValue(['https://second.example/']);
    expect(await filler.fillTab(42, 'u1', 'login')).toBe(true);
    expect(await filler.fillIntoFrame(42, 0, 'https://second.example/sign-in', 'u1', 'login')).toBe(true);
    expect(sendToFrame).toHaveBeenCalledTimes(2);

    vi.mocked(session.offeredUrls).mockReturnValue(['https://third.example/']);
    expect(await filler.fillTab(42, 'u1', 'login')).toBe(false);
    expect(sendToFrame).toHaveBeenCalledTimes(2);
  });

  it('refuses when the tab URL no longer matches the item site (no secret fetched)', async () => {
    const { filler, sendToFrame, entrySecrets } = setup('https://evil.example/sign-in');
    expect(await filler.fillTab(42, 'u1', 'login')).toBe(false);
    expect(entrySecrets).not.toHaveBeenCalled();
    expect(sendToFrame).not.toHaveBeenCalled();
  });

  it('does not send into a cross-origin http frame', async () => {
    const { filler, frames, sendToFrame } = setup('https://app.example/sign-in');
    frames.record({
      tabId: 42, frameId: 2, url: 'http://app.example/insecure-frame', origin: 'http://app.example',
      intent: 'login', kinds: ['password'], ts: 1,
    });
    // The http frame is a different origin from the https top page: the
    // top frame (https) is the only candidate left, and it matches.
    expect(await filler.fillTab(42, 'u1', 'login')).toBe(true);
    expect(sendToFrame.mock.calls.map(call => call[1])).toEqual([0]);
  });

  it('tries the next candidate when a frame has no receiver', async () => {
    const { filler, frames, sendToFrame } = setup();
    frames.record({
      tabId: 42, frameId: 3, url: 'https://app.example/frame-a', origin: 'https://app.example',
      intent: 'login', kinds: ['password'], ts: 1,
    });
    frames.record({
      tabId: 42, frameId: 4, url: 'https://app.example/frame-b', origin: 'https://app.example',
      intent: 'login', kinds: ['password'], ts: 2,
    });
    sendToFrame.mockImplementationOnce(async () => {
      throw new Error('no receiver');
    });
    expect(await filler.fillTab(42, 'u1', 'login')).toBe(true);
    expect(sendToFrame.mock.calls.map(call => call[1])).toEqual([3, 4]);
  });

  it('otp fill sends only the code', async () => {
    const { filler, sendToFrame } = setup();
    expect(await filler.fillTab(42, 'u1', 'otp')).toBe(true);
    expect(sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 0, {
      type: 'fill', uuid: 'u1', totp: '654321',
    });
  });

  it('fillGenerated prefers a frame that reported a new-password field', async () => {
    const { filler, frames, sendToFrame } = setup();
    frames.record({
      tabId: 42, frameId: 7, url: 'https://app.example/signup', origin: 'https://app.example',
      intent: 'signup', kinds: ['newPassword', 'newPassword'], ts: 1,
    });
    expect(await filler.fillGenerated(42, 'Generated-1!')).toBe(true);
    expect(sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 7, {
      type: 'fillGenerated', password: 'Generated-1!',
    });
  });

  it('fillFrameDetailed refuses and fetches no secrets if top-frame tab navigated to another site', async () => {
    const { filler, sendToFrame, entrySecrets } = setup('https://evil.example/phish');
    const outcome = await filler.fillFrameDetailed(42, 0, 'https://app.example/sign-in', 'u1', 'login');
    expect(outcome.filled).toBe(false);
    expect(entrySecrets).not.toHaveBeenCalled();
    expect(sendToFrame).not.toHaveBeenCalled();
  });

  it('FrameRegistry: forgetTab during async hydrate does not resurrect stale frames', async () => {
    let resolveGet!: (val: Record<string, unknown>) => void;
    const area = {
      get: () => new Promise<Record<string, unknown>>(resolve => { resolveGet = resolve; }),
      set: vi.fn(async () => {}),
      remove: vi.fn(async () => {}),
    };
    const frames = new FrameRegistry(area);
    const hydrating = frames.hydrate(42);
    frames.forgetTab(42);
    resolveGet({
      'frames:42': [{
        tabId: 42, frameId: 5, url: 'https://app.example/old', origin: 'https://app.example',
        intent: 'login', kinds: ['password'], ts: 1,
      }],
    });
    await hydrating;
    expect(frames.hasLoginFrame(42)).toBe(false);
    expect(frames.candidates(42, 'https://app.example/', 'login').map(f => f.frameId)).toEqual([0]);
  });
});
