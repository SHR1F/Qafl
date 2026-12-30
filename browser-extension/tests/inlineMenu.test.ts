// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { closeInlineMenu, menuWidth, openInlineMenu } from '../src/content/ui/inlineMenu';
import { setUiLanguage } from '../src/content/ui/strings';

const EXT = 'chrome-extension://fixture';

let sent: Record<string, unknown>[];

function rectImpl(this: HTMLElement): DOMRect {
  const el = this as HTMLElement;
  return new DOMRect(
    Number(el.dataset.x ?? 100),
    Number(el.dataset.y ?? 40),
    Number(el.dataset.w ?? 240),
    Number(el.dataset.h ?? 36),
  );
}

function messageToMenu(iframe: HTMLIFrameElement, data: Record<string, unknown>, origin = EXT): void {
  const event = new MessageEvent('message', { data, origin });
  Object.defineProperty(event, 'source', { value: iframe.contentWindow });
  window.dispatchEvent(event);
}

function tokenOf(iframe: HTMLIFrameElement): string {
  return new URLSearchParams(iframe.src.split('#')[1]).get('token')!;
}

function dispatchKeydown(target: Element, key: string): void {
  target.dispatchEvent(new KeyboardEvent('keydown', { key, bubbles: true, cancelable: true }));
}

beforeEach(() => {
  document.body.innerHTML = '<input type="password" autocomplete="current-password">';
  sent = [];
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(rectImpl);
  vi.stubGlobal('requestAnimationFrame', (cb: FrameRequestCallback) => { cb(0); return 1; });
  vi.stubGlobal('cancelAnimationFrame', () => {});
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture',
      getURL: (path: string) => EXT + '/' + path,
      sendMessage: async (message: Record<string, unknown>) => { sent.push(message); return { ok: true, value: undefined }; },
    },
  });
  Object.defineProperty(window, 'innerWidth', { value: 1024, configurable: true });
  Object.defineProperty(window, 'innerHeight', { value: 768, configurable: true });
  Object.defineProperty(document, 'elementsFromPoint', {
    value: () => {
      const frame = document.querySelector('iframe');
      return frame ? [frame, document.body] : [document.body];
    },
    configurable: true,
  });
});

afterEach(() => {
  closeInlineMenu();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

const anchor = () => document.querySelector<HTMLInputElement>('input')!;

describe('inline menu host', () => {
  it('opens an extension iframe as wide as the field (at least 280px) under it and registers menuOpen', () => {
    openInlineMenu(anchor(), 'password', 'https://example.com/login');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    expect(iframe).toBeTruthy();
    expect(iframe.src).toContain('menu.html#');
    expect(new URLSearchParams(iframe.src.split('#')[1]).get('kind')).toBe('password');
    expect(new URLSearchParams(iframe.src.split('#')[1]).get('url')).toBe('https://example.com/login');
    expect(iframe.style.width).toBe('280px'); // a 240px field: the 280px minimum
    expect(iframe.style.top).toBe('82px'); // 40 + 36 + 6
    expect(iframe.style.left).toBe('100px');
    expect(sent).toContainEqual(expect.objectContaining({
      type: 'menuOpen', kind: 'password', url: 'https://example.com/login',
    }));
  });

  it('flips above the field when there is no room below', () => {
    anchor().dataset.y = '700';
    openInlineMenu(anchor(), 'username', 'https://example.com/');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    messageToMenu(iframe, { type: 'qafl:resize', token, height: 300 });
    expect(iframe.style.height).toBe('300px');
    expect(iframe.style.top).toBe('394px'); // 700 - 300 - 6
  });

  it('honours a resize only from the extension origin and the menu frame', () => {
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    messageToMenu(iframe, { type: 'qafl:resize', token, height: 222 }, 'https://evil.test');
    expect(iframe.style.height).toBe('120px');
    const forged = new MessageEvent('message', {
      data: { type: 'qafl:resize', token, height: 222 }, origin: EXT,
    });
    Object.defineProperty(forged, 'source', { value: window });
    window.dispatchEvent(forged);
    expect(iframe.style.height).toBe('120px');
    messageToMenu(iframe, { type: 'qafl:resize', token, height: 222 });
    expect(iframe.style.height).toBe('222px');
  });

  it('refuses selection inside the 300ms click-delay window, then relays it', () => {
    const realNow = Date.now();
    const nowSpy = vi.spyOn(Date, 'now').mockReturnValue(realNow);
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    // elementsFromPoint is absent in jsdom: coverage check must not refuse.
    messageToMenu(iframe, { type: 'qafl:menu-select', token, uuid: 'u1', isTrusted: true });
    expect(sent.some(m => m.type === 'menuSelect')).toBe(false);
    expect(document.querySelector('iframe')).toBeTruthy();
    nowSpy.mockReturnValue(realNow + 400);
    messageToMenu(iframe, { type: 'qafl:menu-select', token, uuid: 'u1', isTrusted: true });
    expect(sent).toContainEqual({ type: 'menuSelect', token, uuid: 'u1', isTrusted: true, confirmed: false, otherSite: false });
    expect(document.querySelector('iframe')).toBeNull();
  });

  it('a menu covered and then uncovered needs another 300 ms in view before a choice counts', () => {
    let report: ((entries: IntersectionObserverEntry[]) => void) | undefined;
    vi.stubGlobal('IntersectionObserver', class {
      constructor(callback: (entries: IntersectionObserverEntry[]) => void) { report = callback; }
      observe() {}
      disconnect() {}
    });
    const realNow = Date.now();
    const nowSpy = vi.spyOn(Date, 'now').mockReturnValue(realNow);
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    const seen = (isVisible: boolean) =>
      report?.([{ target: iframe, isIntersecting: isVisible, isVisible } as unknown as IntersectionObserverEntry]);
    seen(true);
    nowSpy.mockReturnValue(realNow + 1000);
    seen(false); // the page covered the menu ...
    nowSpy.mockReturnValue(realNow + 1100);
    seen(true); // ... and uncovered it just before the click
    nowSpy.mockReturnValue(realNow + 1200);
    messageToMenu(iframe, { type: 'qafl:menu-select', token, uuid: 'u1', isTrusted: true });
    expect(sent.some(m => m.type === 'menuSelect')).toBe(false);
    nowSpy.mockReturnValue(realNow + 1450);
    messageToMenu(iframe, { type: 'qafl:menu-select', token, uuid: 'u1', isTrusted: true });
    expect(sent.some(m => m.type === 'menuSelect')).toBe(true);
    vi.unstubAllGlobals();
  });

  it('relays a confirmed login for another site with its mark, through the same gate', () => {
    const realNow = Date.now();
    vi.spyOn(Date, 'now').mockReturnValue(realNow);
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    vi.spyOn(Date, 'now').mockReturnValue(realNow + 400);
    messageToMenu(iframe, { type: 'qafl:menu-select', token, uuid: 'far', isTrusted: true, confirmed: true, otherSite: true });
    expect(sent).toContainEqual({ type: 'menuSelect', token, uuid: 'far', isTrusted: true, confirmed: true, otherSite: true });
  });

  it('a choice pins the field first and sends no close that could race the fill', () => {
    const realNow = Date.now();
    vi.spyOn(Date, 'now').mockReturnValue(realNow);
    const pinned: HTMLInputElement[] = [];
    openInlineMenu(anchor(), 'password', 'https://example.com/', { onSelect: field => pinned.push(field) });
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    vi.spyOn(Date, 'now').mockReturnValue(realNow + 400);
    messageToMenu(iframe, { type: 'qafl:menu-select', token, uuid: 'u1', isTrusted: true });
    expect(pinned).toEqual([anchor()]);
    expect(sent.filter(m => m.type === 'menuSelect')).toHaveLength(1);
    expect(sent.some(m => m.type === 'menuClose')).toBe(false);
    expect(document.querySelector('iframe')).toBeNull();
  });

  it('follows the field when the page replaces it while the menu is open', () => {
    document.body.innerHTML = '<input id="pw" name="password" type="password" autocomplete="current-password">';
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    const fresh = document.createElement('input');
    fresh.id = 'pw';
    fresh.type = 'password';
    anchor().replaceWith(fresh);
    window.dispatchEvent(new Event('resize'));
    // The menu stays open and now hangs under the new field.
    expect(document.querySelector('iframe')).toBeTruthy();
    window.dispatchEvent(new KeyboardEvent('keydown'));
    fresh.focus();
    expect(document.querySelector('iframe')).toBeTruthy();
  });

  it('refuses selection when the menu is covered, and closes', () => {
    const realNow = Date.now();
    vi.spyOn(Date, 'now').mockReturnValue(realNow);
    const overlay = document.createElement('div');
    document.body.append(overlay);
    // The covered check samples points; jsdom lacks elementsFromPoint, so the
    // gate sees no coverage information and refuses on the overlay returns.
    Object.defineProperty(document, 'elementsFromPoint', {
      value: () => [overlay, document.body], configurable: true,
    });
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    vi.spyOn(Date, 'now').mockReturnValue(realNow + 1000);
    messageToMenu(iframe, { type: 'qafl:menu-select', token, uuid: 'u1', isTrusted: true });
    expect(sent.some(m => m.type === 'menuSelect')).toBe(false);
    expect(document.querySelector('iframe')).toBeNull();
  });

  it('"Use a passkey" passes the same gate: a real press, 300 ms in view', () => {
    const realNow = Date.now();
    vi.spyOn(Date, 'now').mockReturnValue(realNow);
    const onPasskey = vi.fn();
    const open = () => {
      openInlineMenu(anchor(), 'username', 'https://example.com/', { onPasskey });
      const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
      return { iframe, token: tokenOf(iframe) };
    };
    const first = open();
    expect(new URLSearchParams(first.iframe.src.split('#')[1]).get('passkey')).toBe('1');
    messageToMenu(first.iframe, { type: 'qafl:menu-passkey', token: first.token, isTrusted: true });
    vi.spyOn(Date, 'now').mockReturnValue(realNow + 400);
    messageToMenu(first.iframe, { type: 'qafl:menu-passkey', token: first.token, isTrusted: false });
    expect(onPasskey).not.toHaveBeenCalled();
    const second = open();
    vi.spyOn(Date, 'now').mockReturnValue(realNow + 800);
    messageToMenu(second.iframe, { type: 'qafl:menu-passkey', token: second.token, isTrusted: true });
    expect(onPasskey).toHaveBeenCalledTimes(1);
    expect(document.querySelector('iframe')).toBeNull();
  });

  it('ignores untrusted selection and closes the menu', () => {
    const realNow = Date.now();
    vi.spyOn(Date, 'now').mockReturnValue(realNow + 1000);
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    // visibleAt was captured with the mocked clock above; untrusted is refused regardless.
    messageToMenu(iframe, { type: 'qafl:menu-select', token, uuid: 'u1', isTrusted: false });
    expect(sent.some(m => m.type === 'menuSelect')).toBe(false);
    expect(document.querySelector('iframe')).toBeNull();
  });

  it('ArrowDown in the field moves focus into the menu; menu close returns focus to the field', () => {
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    anchor().focus();
    const focusSpy = vi.spyOn(iframe, 'focus');
    dispatchKeydown(anchor(), 'ArrowDown');
    // jsdom does not move activeElement into frames; the focus() call is the mechanism.
    expect(focusSpy).toHaveBeenCalled();
    // The menu page posts this on Esc; the host closes and refocuses the field.
    messageToMenu(iframe, { type: 'qafl:menu-close', token });
    expect(document.querySelector('iframe')).toBeNull();
    expect(sent.some(m => m.type === 'menuClose')).toBe(true);
    expect(document.activeElement).toBe(anchor());
  });

  it('Arabic (Settings → Language): the menu aligns its trailing edge with the field', () => {
    setUiLanguage('ar');
    try {
      openInlineMenu(anchor(), 'username', 'https://example.com/');
      const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
      expect(iframe.style.left).toBe('60px'); // 100 + 240 - 280
    } finally {
      setUiLanguage('en');
    }
  });

  it('a right-to-left page does not mirror an English menu', () => {
    document.body.innerHTML = '<div dir="rtl"><input type="text" autocomplete="username"></div>';
    const el = document.querySelector<HTMLInputElement>('input')!;
    openInlineMenu(el, 'username', 'https://example.com/');
    expect(document.querySelector<HTMLIFrameElement>('iframe')!.style.left).toBe('100px');
  });

  it('menu width follows the field between 280 and 360 px, inside the window', () => {
    expect(menuWidth(240, 1024)).toBe(280);
    expect(menuWidth(300, 1024)).toBe(300);
    expect(menuWidth(640, 1024)).toBe(360);
    expect(menuWidth(640, 300)).toBe(284);
  });

  it('closeInlineMenu removes the iframe and notifies the background', () => {
    openInlineMenu(anchor(), 'otp', 'https://example.com/otp');
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = tokenOf(iframe);
    closeInlineMenu();
    expect(document.querySelector('iframe')).toBeNull();
    expect(sent).toContainEqual({ type: 'menuClose', token });
  });

  it('keeps the menu open when focusin originates from an anchor inside an open shadow root', () => {
    document.body.innerHTML = '<div id="shadow-host"></div>';
    const host = document.getElementById('shadow-host')!;
    const root = host.attachShadow({ mode: 'open' });
    root.innerHTML = '<input type="password" autocomplete="current-password">';
    const shadowInput = root.querySelector('input')!;
    openInlineMenu(shadowInput, 'password', 'https://example.com/');
    expect(document.querySelector('iframe')).toBeTruthy();
    shadowInput.dispatchEvent(new FocusEvent('focusin', { bubbles: true, composed: true }));
    expect(document.querySelector('iframe')).toBeTruthy();
  });

  it('cancels a pending reposition animation frame when closing', () => {
    const cancelSpy = vi.fn();
    vi.stubGlobal('requestAnimationFrame', () => 99);
    vi.stubGlobal('cancelAnimationFrame', cancelSpy);
    openInlineMenu(anchor(), 'password', 'https://example.com/');
    window.dispatchEvent(new Event('resize'));
    closeInlineMenu();
    expect(cancelSpy).toHaveBeenCalledWith(99);
  });
});
