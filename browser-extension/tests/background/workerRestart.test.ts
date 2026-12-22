import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { handleMessage } from '../../src/background/router';
import type { MenuSession, RouterDeps } from '../../src/background/router';
import { Filler, FrameRegistry } from '../../src/background/fill';
import { PersistedMap } from '../../src/background/sessionStore';
import type { KeyValueArea } from '../../src/background/sessionStore';
import type { Session } from '../../src/background/session';
import type { EntrySummary } from '../../src/shared/contract';

/**
 * MV3 stops an idle service worker and starts a new one on the next
 * message, with empty module state. These tests rebuild the router and
 * filler over the same session-storage area, as a restart does.
 */

const runtimeId = 'fixture-extension-id';
const tabUrl = 'https://app.example/sign-in';
const summary: EntrySummary = {
  uuid: 'u1', title: 'Example', username: 'alice', url: tabUrl,
  group: '', database: 'Vault', hasTotp: false, hasPasskey: false, favorite: false, expired: false,
};

function memoryArea(): KeyValueArea & { data: Map<string, unknown> } {
  const data = new Map<string, unknown>();
  return {
    data,
    get: async key => key === null ? Object.fromEntries(data) : { [key]: data.get(key) },
    set: async items => { for (const [key, value] of Object.entries(items)) data.set(key, value); },
    remove: async keys => { for (const key of [keys].flat()) data.delete(key); },
  };
}

/** A fresh worker: new module objects over the same storage area. */
function worker(area: KeyValueArea, reply: unknown = true) {
  const session = {
    siteLogins: vi.fn(async () => [summary]),
    summaryFor: vi.fn(() => summary),
    offeredUrls: vi.fn((): string[] => []),
    entrySecrets: vi.fn(async (uuid: string) => ({ uuid, username: 'alice', password: 'fixture-secret' })),
  };
  const frames = new FrameRegistry(area);
  const sendToFrame = vi.fn(async (_tabId: number, _frameId: number, _message: unknown) => reply);
  const filler = new Filler({
    session: session as unknown as Session, frames, getTab: async () => ({ url: tabUrl }), sendToFrame,
  });
  const deps = {
    session: session as unknown as Session, filler, frames,
    menuSessions: new PersistedMap<MenuSession>('menu:', area),
  } as unknown as RouterDeps;
  return { deps, frames, filler, sendToFrame };
}

const contentSender = (frameId = 0) => ({
  id: runtimeId, url: tabUrl, origin: 'https://app.example', frameId,
  documentId: 'doc-1', documentLifecycle: 'active', tab: { id: 42, url: tabUrl },
});

beforeEach(() => {
  vi.stubGlobal('chrome', { runtime: { id: runtimeId } });
});
afterEach(() => {
  vi.unstubAllGlobals();
});

describe('inline menu across a worker restart', () => {
  it('a choice made after the worker restarted still fills the frame that opened the menu', async () => {
    const area = memoryArea();
    const before = worker(area);
    const token = 'tok-restart-1';
    expect(await handleMessage({ type: 'menuOpen', token, kind: 'username', url: tabUrl },
      contentSender(5), before.deps)).toEqual({ ok: true });

    const after = worker(area);
    expect(await handleMessage({ type: 'menuSelect', token, uuid: 'u1', isTrusted: true },
      contentSender(5), after.deps)).toEqual({ ok: true });
    expect(after.sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 5, {
      type: 'fill', uuid: 'u1', username: 'alice', password: 'fixture-secret',
    });
  });

  it('a choice consumes the menu: the same token cannot fill twice', async () => {
    const area = memoryArea();
    const { deps, sendToFrame } = worker(area);
    const token = 'tok-once';
    await handleMessage({ type: 'menuOpen', token, kind: 'username', url: tabUrl }, contentSender(), deps);
    expect(await handleMessage({ type: 'menuSelect', token, uuid: 'u1', isTrusted: true },
      contentSender(), deps)).toEqual({ ok: true });
    expect(await handleMessage({ type: 'menuSelect', token, uuid: 'u1', isTrusted: true },
      contentSender(), deps)).toMatchObject({ ok: false });
    expect(sendToFrame).toHaveBeenCalledTimes(1);
    expect([...area.data.keys()].filter(key => key.startsWith('menu:'))).toEqual([]);
  });

  it('a close that arrives after the choice does not cancel the fill', async () => {
    const area = memoryArea();
    const { deps, sendToFrame } = worker(area);
    const token = 'tok-race';
    await handleMessage({ type: 'menuOpen', token, kind: 'username', url: tabUrl }, contentSender(), deps);
    const [picked] = await Promise.all([
      handleMessage({ type: 'menuSelect', token, uuid: 'u1', isTrusted: true }, contentSender(), deps),
      handleMessage({ type: 'menuClose', token }, contentSender(), deps),
    ]);
    expect(picked).toEqual({ ok: true });
    expect(sendToFrame).toHaveBeenCalledTimes(1);
  });

  it('expired menus are purged from storage when the next one opens', async () => {
    const area = memoryArea();
    const { deps } = worker(area);
    area.data.set('menu:old', { tabId: 1, frameId: 0, url: tabUrl, kind: 'username', expiresAt: 1 });
    await handleMessage({ type: 'menuOpen', token: 'tok-new', kind: 'username', url: tabUrl }, contentSender(), deps);
    expect(area.data.has('menu:old')).toBe(false);
    expect(area.data.has('menu:tok-new')).toBe(true);
  });
});

describe('frame list across a worker restart', () => {
  it('a popup fill after a restart still goes to the iframe that holds the form', async () => {
    const area = memoryArea();
    const before = worker(area);
    before.frames.record({
      tabId: 42, frameId: 3, url: tabUrl, origin: 'https://app.example', intent: 'login', kinds: ['password'], ts: 1,
    });
    await new Promise(resolve => setTimeout(resolve, 0));
    const after = worker(area);
    expect(await after.filler.fillTab(42, 'u1', 'login')).toBe(true);
    expect(after.sendToFrame.mock.calls[0][1]).toBe(3);
  });

  it('forgetting a tab removes its stored frames', async () => {
    const area = memoryArea();
    const { frames } = worker(area);
    frames.record({ tabId: 42, frameId: 3, url: tabUrl, origin: 'https://app.example', intent: 'login', kinds: [], ts: 1 });
    await new Promise(resolve => setTimeout(resolve, 0));
    frames.forgetTab(42);
    await new Promise(resolve => setTimeout(resolve, 0));
    expect(area.data.has('frames:42')).toBe(false);
  });
});

describe('fill replies', () => {
  it('a frame that answers false (nothing filled) passes the fill on to the next frame', async () => {
    const area = memoryArea();
    const { frames, filler, sendToFrame } = worker(area);
    frames.record({ tabId: 42, frameId: 3, url: tabUrl, origin: 'https://app.example', intent: 'login', kinds: ['password'], ts: 1 });
    sendToFrame.mockImplementationOnce(async () => false);
    expect(await filler.fillTab(42, 'u1', 'login')).toBe(true);
    expect(sendToFrame.mock.calls.map(call => call[1])).toEqual([3, 0]);
  });

  it('a menu fill reports failure when the frame filled nothing', async () => {
    const area = memoryArea();
    const { filler } = worker(area, false);
    expect(await filler.fillIntoFrame(42, 0, tabUrl, 'u1', 'login')).toBe(false);
  });
});

describe('frames from another site', () => {
  const crossSender = {
    id: runtimeId, url: 'https://idp.example.net/widget', origin: 'https://idp.example.net', frameId: 4,
    documentId: 'doc-2', documentLifecycle: 'active', tab: { id: 42, url: tabUrl },
  };

  it('a choice in a cross-site frame fills only when the menu says it was confirmed', async () => {
    const area = memoryArea();
    const { deps, sendToFrame } = worker(area);
    const idpSummary = { ...summary, url: 'https://idp.example.net/' };
    (deps.session as unknown as { summaryFor: () => unknown }).summaryFor = () => idpSummary;
    await handleMessage({ type: 'menuOpen', token: 'tok-x', kind: 'username', url: crossSender.url },
      crossSender, deps);
    expect(await handleMessage({ type: 'menuSelect', token: 'tok-x', uuid: 'u1', isTrusted: true },
      crossSender, deps)).toMatchObject({ ok: false });
    expect(sendToFrame).not.toHaveBeenCalled();
    expect(await handleMessage({ type: 'menuSelect', token: 'tok-x', uuid: 'u1', isTrusted: true, confirmed: true },
      crossSender, deps)).toEqual({ ok: true });
    expect(sendToFrame).toHaveBeenCalledExactlyOnceWith(42, 4, expect.objectContaining({ type: 'fill' }));
  });

  it('a same-site frame needs no confirmation', async () => {
    const area = memoryArea();
    const { deps, sendToFrame } = worker(area);
    await handleMessage({ type: 'menuOpen', token: 'tok-s', kind: 'username', url: tabUrl }, contentSender(2), deps);
    expect(await handleMessage({ type: 'menuSelect', token: 'tok-s', uuid: 'u1', isTrusted: true },
      contentSender(2), deps)).toEqual({ ok: true });
    expect(sendToFrame).toHaveBeenCalledTimes(1);
  });
});
