// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { attachFieldIcon, setFieldIconsLocked } from '../src/content/ui/fieldIcon';

const shadows = new Map<Element, ShadowRoot>();

function rectFor(this: HTMLElement): DOMRect {
  return new DOMRect(
    Number((this as HTMLElement).dataset.x ?? 100),
    Number((this as HTMLElement).dataset.y ?? 40),
    Number((this as HTMLElement).dataset.w ?? 240),
    Number((this as HTMLElement).dataset.h ?? 36),
  );
}

beforeEach(() => {
  shadows.clear();
  document.body.innerHTML = '';
  const original = Element.prototype.attachShadow;
  vi.spyOn(Element.prototype, 'attachShadow').mockImplementation(function (this: Element, init: ShadowRootInit) {
    const root = original.call(document.createElement('div'), init);
    shadows.set(this, root);
    return root;
  });
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(rectFor);
  vi.stubGlobal('requestAnimationFrame', (callback: FrameRequestCallback) => { callback(0); return 1; });
  vi.stubGlobal('cancelAnimationFrame', () => {});
  Object.defineProperty(window, 'innerWidth', { value: 1024, configurable: true });
  Object.defineProperty(window, 'innerHeight', { value: 768, configurable: true });
});

afterEach(() => {
  vi.restoreAllMocks();
  // Tests that stand in for hit testing must not leak it to the next test.
  delete (document as unknown as { elementsFromPoint?: unknown }).elementsFromPoint;
});

function input(html = '<input type="password" autocomplete="current-password">'): HTMLInputElement {
  document.body.innerHTML = html;
  return document.querySelector<HTMLInputElement>('input')!;
}

function hostOf(el: HTMLInputElement): HTMLElement {
  return document.querySelector<HTMLElement>('[data-qafl-field-icon]')!;
}

describe('field icon', () => {
  it('places the mark at the trailing edge in LTR on focus, at 60% opacity', () => {
    const el = input();
    const detach = attachFieldIcon(el, 'password', vi.fn());
    const host = hostOf(el);
    expect(host.style.opacity).toBe('0');
    el.focus();
    el.dispatchEvent(new Event('focus'));
    expect(host.style.left).toBe('312px'); // 100 + 240 - 24 - 4 (right edge, inset)
    expect(host.style.top).toBe('46px'); // 40 + (36-24)/2
    expect(host.style.opacity).toBe('0.6');
    detach();
  });

  it('stays shown, at full strength with a teal ring, while the keyboard is on the icon itself', () => {
    const el = input();
    const detach = attachFieldIcon(el, 'password', vi.fn());
    const host = hostOf(el);
    el.focus();
    el.dispatchEvent(new Event('focus'));
    const button = shadows.get(host)!.querySelector('button')!;
    el.dispatchEvent(new Event('blur'));
    button.dispatchEvent(new Event('focus'));
    expect(host.style.visibility).toBe('visible');
    expect(host.style.opacity).toBe('1');
    expect(shadows.get(host)!.querySelector('style')!.textContent).toMatch(/focus-visible \{ outline: 2px solid #0B7F63; outline-offset: 2px; \}/);
    button.dispatchEvent(new Event('blur'));
    expect(host.style.visibility).toBe('hidden');
    detach();
  });

  it('moves to full opacity on hover', () => {
    const el = input();
    const detach = attachFieldIcon(el, 'password', vi.fn());
    const host = hostOf(el);
    el.dispatchEvent(new Event('pointerenter'));
    expect(host.style.opacity).toBe('1');
    expect(host.style.visibility).toBe('visible');
    el.dispatchEvent(new Event('pointerleave'));
    // Still focused? No focus in this test, so it hides again.
    expect(host.style.opacity).toBe('0');
    detach();
  });

  it('places the mark at the leading edge in RTL', () => {
    const el = input('<div dir="rtl"><input type="text" autocomplete="username"></div>');
    const detach = attachFieldIcon(el, 'username', vi.fn());
    const host = hostOf(el);
    el.focus();
    el.dispatchEvent(new Event('focus'));
    expect(host.style.left).toBe('104px'); // rect.left + 4
    expect(host.style.opacity).toBe('0.6');
    detach();
  });

  it('hides when the page has its own element at the icon spot', () => {
    const el = input();
    const overlay = document.createElement('span');
    overlay.className = 'page-icon';
    document.body.append(overlay);
    Object.defineProperty(document, 'elementsFromPoint', {
      value: () => [overlay, el, document.body],
      configurable: true,
    });
    const detach = attachFieldIcon(el, 'password', vi.fn());
    const host = hostOf(el);
    el.focus();
    el.dispatchEvent(new Event('focus'));
    expect(host.style.opacity).toBe('0');
    expect(host.style.visibility).toBe('hidden');
    detach();
  });

  it('steps inwards past a page control at the trailing edge (a show-password eye)', () => {
    const el = input();
    const eye = document.createElement('button');
    document.body.append(eye);
    // The eye covers the trailing 32 px of the field (x 308-340).
    Object.defineProperty(document, 'elementsFromPoint', {
      value: (x: number) => (x >= 308 ? [eye, el, document.body] : [el, document.body]),
      configurable: true,
    });
    const detach = attachFieldIcon(el, 'password', vi.fn());
    const host = hostOf(el);
    el.focus();
    el.dispatchEvent(new Event('focus'));
    expect(host.style.visibility).toBe('visible');
    expect(host.style.left).toBe('280px'); // 312 - 32: one step inwards
    detach();
  });

  it('a field inside an open shadow root is not mistaken for a page control', () => {
    document.body.innerHTML = '<div id="host"></div>';
    const hostElement = document.getElementById('host')!;
    // A real open shadow root for the page's component (the suite's stub
    // only stands in for the icon's own closed root).
    (Element.prototype.attachShadow as unknown as { mockRestore(): void }).mockRestore();
    const root = hostElement.attachShadow({ mode: 'open' });
    root.innerHTML = '<input type="password" autocomplete="current-password">';
    const el = root.querySelector('input')!;
    // Document-level hit testing reports the shadow host, not the input.
    Object.defineProperty(document, 'elementsFromPoint', {
      value: () => [hostElement, document.body],
      configurable: true,
    });
    const detach = attachFieldIcon(el, 'password', vi.fn());
    el.focus();
    el.dispatchEvent(new Event('focus'));
    expect(hostOf(el).style.visibility).toBe('visible');
    detach();
  });

  it('shows at once for a field that is already under the pointer when it is detected', () => {
    const el = input();
    const matches = Element.prototype.matches;
    vi.spyOn(Element.prototype, 'matches').mockImplementation(function (this: Element, selector: string) {
      return selector === ':hover' ? this === el : matches.call(this, selector);
    });
    const detach = attachFieldIcon(el, 'password', vi.fn());
    expect(hostOf(el).style.visibility).toBe('visible');
    expect(hostOf(el).style.opacity).toBe('1');
    detach();
  });

  it('opens the menu when the mark is clicked, and detach removes everything', () => {
    const el = input();
    const onOpen = vi.fn();
    const detach = attachFieldIcon(el, 'password', onOpen);
    const host = hostOf(el);
    const shadow = shadows.get(host)!;
    const button = shadow.querySelector('button')!;
    button.dispatchEvent(new MouseEvent('click', { bubbles: true }));
    expect(onOpen).toHaveBeenCalledTimes(1);
    expect(button.getAttribute('aria-label')).toBeTruthy();
    detach();
    expect(document.querySelector('[data-qafl-field-icon]')).toBeNull();
    button.dispatchEvent(new MouseEvent('click', { bubbles: true }));
    expect(onOpen).toHaveBeenCalledTimes(1);
  });

  it('keeps the host reset with all: initial so page styles cannot move it', () => {
    const el = input();
    const detach = attachFieldIcon(el, 'password', vi.fn());
    const host = hostOf(el);
    expect(host.style.getPropertyValue('all')).toBe('initial');
    expect(host.style.getPropertyPriority('position')).toBe('important');
    expect(shadows.get(host)).toBeTruthy();
    detach();
  });

  it('respects explicit dir="ltr" on an input nested inside a dir="rtl" container', () => {
    const el = input('<div dir="rtl"><input dir="ltr" type="text" autocomplete="username"></div>');
    const detach = attachFieldIcon(el, 'username', vi.fn());
    const host = hostOf(el);
    el.focus();
    el.dispatchEvent(new Event('focus'));
    expect(host.style.left).toBe('312px'); // LTR trailing edge, not 104px
    detach();
  });

  it('shows on 18px-tall inputs and cancels pending animation frame on detach', () => {
    const cancelSpy = vi.fn();
    let queued: FrameRequestCallback | undefined;
    vi.stubGlobal('requestAnimationFrame', (cb: FrameRequestCallback) => { queued = cb; return 42; });
    vi.stubGlobal('cancelAnimationFrame', cancelSpy);
    const el = input('<input data-h="18" type="password">');
    const detach = attachFieldIcon(el, 'password', vi.fn());
    el.focus();
    el.dispatchEvent(new Event('focus'));
    queued?.(0);
    expect(hostOf(el).style.visibility).toBe('visible');
    el.dispatchEvent(new Event('pointerenter'));
    detach();
    expect(cancelSpy).toHaveBeenCalledWith(42);
  });

  it('shows whether the vault is open, on icons already there and on new ones', () => {
    const el = input();
    const detach = attachFieldIcon(el, 'password', vi.fn());
    const mark = () => shadows.get(hostOf(el))!.querySelector<SVGSVGElement>('.live-mark')!;
    expect(mark().dataset.state).toBe('open');
    setFieldIconsLocked(true);
    expect(mark().dataset.state).toBe('locked');
    detach();
    const again = attachFieldIcon(el, 'password', vi.fn());
    expect(mark().dataset.state).toBe('locked');
    setFieldIconsLocked(false);
    expect(mark().dataset.state).toBe('open');
    again();
  });

  it('keeps its lock state out of the page: nothing on the element the page can see changes', () => {
    const el = input();
    const detach = attachFieldIcon(el, 'password', vi.fn());
    const before = hostOf(el).outerHTML;
    setFieldIconsLocked(true);
    expect(hostOf(el).outerHTML).toBe(before);
    setFieldIconsLocked(false);
    detach();
  });
});
