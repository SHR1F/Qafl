// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { authorizeMenuClick, hostVisibility } from '../src/content/ui/visibility';

function hostElement(html: string): HTMLElement {
  document.body.innerHTML = html;
  return document.querySelector<HTMLElement>('[data-host]')!;
}

function topmost(elements: Element[]) {
  Object.defineProperty(document, 'elementsFromPoint', {
    value: () => elements, configurable: true,
  });
}

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(10, 10, 200, 40);
  });
  Object.defineProperty(window, 'innerWidth', { value: 1024, configurable: true });
  Object.defineProperty(window, 'innerHeight', { value: 768, configurable: true });
});

describe('inline menu visibility gate', () => {
  it('accepts a fully visible, topmost iframe host', () => {
    const host = hostElement('<div data-host style="opacity:1"></div>');
    topmost([host]);
    expect(hostVisibility(host)).toEqual({ visible: true });
  });

  it('refuses when an ancestor makes the menu transparent', () => {
    const host = hostElement('<div style="opacity:0.01"><div data-host></div></div>');
    topmost([host]);
    expect(hostVisibility(host).visible).toBe(false);
  });

  it('refuses when an overlay covers the menu', () => {
    const host = hostElement('<div data-host></div><div class="overlay"></div>');
    const overlay = document.querySelector('.overlay')!;
    topmost([overlay, host]);
    expect(hostVisibility(host).visible).toBe(false);
  });

  it('refuses an off-screen menu', () => {
    vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(-500, -500, 200, 40));
    const host = hostElement('<div data-host></div>');
    topmost([host]);
    expect(hostVisibility(host).visible).toBe(false);
  });

  it('refuses a clipped menu', () => {
    const host = hostElement('<div data-host style="clip-path: inset(100% 0 0 0)"></div>');
    topmost([host]);
    expect(hostVisibility(host).visible).toBe(false);
  });

  it('refuses a blurred/filtered menu', () => {
    const host = hostElement('<div data-host style="filter: blur(8px)"></div>');
    topmost([host]);
    expect(hostVisibility(host).visible).toBe(false);
  });

  it('refuses clicks arriving within 500 ms of the menu appearing', () => {
    const host = hostElement('<div data-host></div>');
    topmost([host]);
    const gate = { token: 't', visibleAt: 1000, iframe: host, intersectionTracked: false };
    expect(authorizeMenuClick(gate, { token: 't', isTrusted: true }, 1200))
      .toEqual({ allowed: false, reason: 'too-early', closeMenu: false });
    expect(authorizeMenuClick(gate, { token: 't', isTrusted: true }, 1600).allowed).toBe(true);
  });

  it('refuses untrusted clicks', () => {
    const host = hostElement('<div data-host></div>');
    topmost([host]);
    const gate = { token: 't', visibleAt: 0, iframe: host, intersectionTracked: false };
    expect(authorizeMenuClick(gate, { token: 't', isTrusted: false }, 5000).allowed).toBe(false);
  });

  it('refuses a mismatched menu token', () => {
    const host = hostElement('<div data-host></div>');
    const gate = { token: 'expected', visibleAt: 0, iframe: host, intersectionTracked: false };
    expect(authorizeMenuClick(gate, { token: 'forged', isTrusted: true }, 5000))
      .toMatchObject({ allowed: false, reason: 'token' });
  });

  it('honours IntersectionObserver v2 invisibility', () => {
    const host = hostElement('<div data-host></div>');
    topmost([host]);
    const gate = { token: 't', visibleAt: 0, iframe: host, intersectionTracked: true, intersectionVisible: false };
    expect(authorizeMenuClick(gate, { token: 't', isTrusted: true }, 5000).allowed).toBe(false);
  });
});
