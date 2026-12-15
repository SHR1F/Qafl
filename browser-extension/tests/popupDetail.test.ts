// @vitest-environment jsdom

import { afterEach, beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry,
  fakeBackground,
  installChrome,
  mountPopupDom,
  unlockedSession,
} from './popupHarness';

const alice = entry('uuid-alice', {
  title: 'Example',
  username: 'alice@example.com',
  url: 'https://example.com/sign-in',
  group: 'Work',
  hasTotp: true,
});

let fake: ReturnType<typeof fakeBackground>;
let close: ReturnType<typeof vi.fn>;
let writeText: ReturnType<typeof vi.fn>;
let totpCalls = 0;
let nextTotp = { totp: '123456', totpPeriod: 30, totpRemaining: 1 };

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession({ features: ['showEntry'] }),
    home: { site: 'example.com', forSite: [alice], favorites: [], recent: [] },
    secrets: (uuid, fields) => {
      if (fields.includes('totp')) {
        totpCalls += 1;
        return { uuid, ...nextTotp };
      }
      if (fields.includes('password')) {
        return { uuid, password: 'K9#mP2!vX7$qR4&nL8' };
      }
      if (fields.includes('notes')) {
        return { uuid, notes: 'fixture note' };
      }
      return { uuid };
    },
  });
  const installed = installChrome(fake);
  close = installed.close;
  writeText = installed.writeText;
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('.detail-code')?.textContent).toBe('123 456'));
});

afterEach(() => {
  vi.useRealTimers();
});

describe('popup right-pane detail view', () => {
  it('renders from memory on open and fetches only OTP lazily (never password or notes)', () => {
    const detail = document.querySelector<HTMLElement>('#popup-detail')!;
    expect(detail.querySelector('.detail-breadcrumb')?.textContent).toBe('Work');
    expect(detail.querySelector('.detail-fill')?.textContent).toBe('Autofill');
    expect(detail.querySelector('.detail-title')?.textContent).toBe('Example');
    expect(detail.querySelector('.detail-host')?.textContent).toBe('example.com');
    expect(detail.querySelector('[data-field="username"]')?.textContent).toContain('alice@example.com');
    expect(detail.querySelector('.detail-password')?.textContent).not.toContain('K9#mP2');
    expect(detail.querySelector('.detail-code')?.textContent).toBe('123 456');
    expect(detail.querySelector('.detail-website')?.textContent).toBe('example.com');

    const ring = detail.querySelector<SVGSVGElement>('svg.ring-detail')!;
    expect(ring.getAttribute('width')).toBe('16');
    expect(ring.dataset.warning).toBe('true');
    expect(ring.getAttribute('aria-label')).toContain('1s');

    // Only TOTP was requested on render; password and notes stayed untouched.
    expect(fake.calls('secrets')).toEqual([
      { type: 'secrets', uuid: 'uuid-alice', fields: ['totp'] },
    ]);
    const notes = detail.querySelector<HTMLDetailsElement>('.detail-notes-box')!;
    expect(notes.open).toBe(false);
    expect(notes.textContent).not.toContain('fixture note');
  });

  it('reveals password lazily on eye toggle with semantic strength and re-masks it', async () => {
    const reveal = document.querySelector<HTMLButtonElement>('.detail-reveal')!;
    expect(reveal.getAttribute('aria-label')).toBe('Reveal password');
    reveal.click();
    await vi.waitFor(() =>
      expect(document.querySelector('.detail-password')?.textContent).toBe('K9#mP2!vX7$qR4&nL8'),
    );
    expect(reveal.getAttribute('aria-pressed')).toBe('true');
    const strength = document.querySelector<HTMLElement>('.detail-strength')!;
    expect(strength.hidden).toBe(false);
    expect(strength.dataset.level).toBe('strong');
    expect(strength.textContent).toBe('Strong');

    reveal.click();
    expect(document.querySelector('.detail-password')?.textContent).not.toContain('K9#mP2');
    expect(reveal.getAttribute('aria-pressed')).toBe('false');
  });

  it('fetches notes lazily when opened, copies them on click, and clears them when closed', async () => {
    const notes = document.querySelector<HTMLDetailsElement>('.detail-notes-box')!;
    notes.open = true;
    notes.dispatchEvent(new Event('toggle'));
    await vi.waitFor(() => expect(document.querySelector('.detail-notes-copy')?.textContent).toContain('fixture note'));
    document.querySelector<HTMLButtonElement>('.detail-notes-copy')!.click();
    await vi.waitFor(() => expect(writeText).toHaveBeenCalledWith('fixture note'));

    notes.open = false;
    notes.dispatchEvent(new Event('toggle'));
    expect(notes.textContent).not.toContain('fixture note');
  });

  it('copies username, password and code with Copied toast and website copy', async () => {
    document.querySelector<HTMLButtonElement>('[data-field="username"]')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'username' }),
    );
    await vi.waitFor(() =>
      expect(document.querySelector('#popup-toast')?.textContent).toBe('Copied · clears in 30s'),
    );

    document.querySelector<HTMLButtonElement>('[data-field="password"]')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'password' }),
    );

    document.querySelector<HTMLButtonElement>('[data-field="totp"]')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'totp' }),
    );

    writeText.mockClear();
    document.querySelector<HTMLButtonElement>('.detail-row-copy-btn')!.click();
    await vi.waitFor(() => expect(writeText).toHaveBeenCalledWith('https://example.com/sign-in'));
    expect(document.querySelector('#popup-toast')?.textContent).toBe('Website copied');
  });

  it('refreshes the one-time code through secrets when the countdown reaches zero', async () => {
    nextTotp = { totp: '123456', totpPeriod: 30, totpRemaining: 1 };
    vi.useFakeTimers();
    // Re-mount detail so its countdown interval runs under fake timers.
    document.querySelector<HTMLButtonElement>('#open-generator')!.click();
    document.querySelector<HTMLButtonElement>('#open-generator')!.click();
    await vi.advanceTimersByTimeAsync(0);
    expect(document.querySelector('.detail-code')?.textContent).toBe('123 456');
    expect(document.querySelector<SVGSVGElement>('svg.ring-detail')?.dataset.warning).toBe('true');

    nextTotp = { totp: '654321', totpPeriod: 30, totpRemaining: 30 };
    const callsBefore = totpCalls;
    await vi.advanceTimersByTimeAsync(1000);
    expect(totpCalls).toBeGreaterThan(callsBefore);
    expect(document.querySelector('.detail-code')?.textContent).toBe('654 321');
    expect(document.querySelector<SVGSVGElement>('svg.ring-detail')?.dataset.warning).toBe('false');
  });

  it('exposes Open in Qafl, Copy website and Edit in Qafl in the 3-dot menu', async () => {
    const trigger = document.querySelector<HTMLButtonElement>('#detail-menu-btn')!;
    trigger.click();
    const menu = document.querySelector<HTMLElement>('#detail-menu')!;
    expect(menu.hidden).toBe(false);
    const items = [...menu.querySelectorAll<HTMLButtonElement>('[role="menuitem"]')];
    expect(items.map(b => b.textContent)).toEqual(['Open in Qafl', 'Copy website', 'Edit in Qafl']);

    document.querySelector<HTMLButtonElement>('#detail-open-qafl')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('openInQafl')).toContainEqual({ type: 'openInQafl', uuid: 'uuid-alice' }),
    );
  });

  it('fills with the Autofill outline button and closes', async () => {
    close.mockClear();
    const fill = document.querySelector<HTMLButtonElement>('.detail-fill')!;
    expect(fill.textContent).toBe('Autofill');
    fill.click();
    await vi.waitFor(() =>
      expect(fake.calls('fillTab')).toContainEqual({ type: 'fillTab', tabId: 7, uuid: 'uuid-alice', kind: 'login' }),
    );
    await vi.waitFor(() => expect(close).toHaveBeenCalled());
  });
});
