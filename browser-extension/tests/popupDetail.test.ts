// @vitest-environment jsdom

import { afterEach, beforeAll, describe, expect, it, vi } from 'vitest';
import { entry, fakeBackground, installChrome, mountPopupDom, unlockedSession, said } from './popupHarness';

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
  await vi.waitFor(() => expect(document.querySelector('.site-code')?.textContent).toBe('123 456'));
  // The card already shows the code; its details open beside the list.
  document.querySelector<HTMLButtonElement>('.site-card-details')!.click();
  await vi.waitFor(() => expect(document.querySelector('.detail-code')?.textContent).toBe('123 456'));
});

afterEach(() => {
  vi.useRealTimers();
});

describe('an item in the wide popup', () => {
  it('renders from memory on open and fetches only OTP lazily (never password or notes)', () => {
    const detail = document.querySelector<HTMLElement>('#popup-detail')!;
    expect(detail.querySelector('.detail-facts')?.textContent).toBe('In Work');
    expect(detail.querySelector('.detail-fill')?.textContent).toBe('Fill this page');
    expect(document.querySelectorAll('#popup-shell button.primary')).toHaveLength(1);
    expect(detail.querySelector('.detail-title')?.textContent).toBe('Example');
    expect(detail.querySelector('.detail-host')?.textContent).toBe('example.com');
    expect(detail.querySelector('[data-field="username"]')?.textContent).toContain('alice@example.com');
    expect(detail.querySelector('.detail-password')?.textContent).not.toContain('K9#mP2');
    expect(detail.querySelector('.detail-code')?.textContent).toBe('123 456');

    const ring = detail.querySelector<SVGSVGElement>('svg.ring-detail')!;
    expect(ring.getAttribute('width')).toBe('18');
    expect(ring.dataset.warning).toBe('true');
    expect(ring.getAttribute('aria-label')).toContain('1 second');

    // Only TOTP was requested on render; password and notes stayed untouched.
    const asked = fake.calls('secrets');
    expect(asked.length).toBeGreaterThan(0);
    for (const call of asked) expect(call).toEqual({ type: 'secrets', uuid: 'uuid-alice', fields: ['totp'] });
    const notes = detail.querySelector<HTMLDetailsElement>('.detail-notes-box')!;
    expect(notes.open).toBe(false);
    expect(notes.textContent).not.toContain('fixture note');
  });

  it('reveals password lazily on eye toggle with semantic strength and re-masks it', async () => {
    const reveal = document.querySelector<HTMLButtonElement>('.detail-reveal')!;
    expect(reveal.getAttribute('aria-label')).toBe('Show password');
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
    await vi.waitFor(() => expect(said()).toBe('Notes copied, clears in 30 seconds'));

    notes.open = false;
    notes.dispatchEvent(new Event('toggle'));
    expect(notes.textContent).not.toContain('fixture note');
  });

  it('a press on a value copies it, and the logo says which', async () => {
    document.querySelector<HTMLButtonElement>('[data-field="username"]')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'username' }),
    );
    await vi.waitFor(() => expect(said()).toBe('Username copied, clears in 30 seconds'));

    document.querySelector<HTMLButtonElement>('[data-field="password"]')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'password' }),
    );

    document.querySelector<HTMLButtonElement>('[data-field="totp"]')!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'totp' }),
    );

    writeText.mockClear();
    document.querySelector<HTMLButtonElement>('.detail-copy-website')!.click();
    await vi.waitFor(() => expect(writeText).toHaveBeenCalledWith('https://example.com/sign-in'));
    await vi.waitFor(() => expect(said()).toBe('Website copied'));
  });

  it('refreshes the one-time code through secrets when the countdown reaches zero', async () => {
    nextTotp = { totp: '123456', totpPeriod: 30, totpRemaining: 1 };
    vi.useFakeTimers();
    // Re-mount detail so its countdown interval runs under fake timers.
    document.querySelector<HTMLButtonElement>('#popup-back')!.click();
    document.querySelector<HTMLButtonElement>('.site-card-details')!.click();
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

  it('opens the item in the Qafl app from the pencil, with no menu in between', async () => {
    expect(document.querySelector('#popup-detail [role="menu"]')).toBeNull();
    const edit = document.querySelector<HTMLButtonElement>('#detail-open-qafl')!;
    expect(edit.getAttribute('aria-label')).toBe('Open in Qafl');
    edit.click();
    await vi.waitFor(() =>
      expect(fake.calls('openInQafl')).toContainEqual({ type: 'openInQafl', uuid: 'uuid-alice' }),
    );
  });

  it('fills with its one green button and closes', async () => {
    close.mockClear();
    const fill = document.querySelector<HTMLButtonElement>('.detail-fill')!;
    fill.click();
    await vi.waitFor(() =>
      expect(fake.calls('fillTab')).toContainEqual({ type: 'fillTab', tabId: 7, uuid: 'uuid-alice', kind: 'login' }),
    );
    await vi.waitFor(() => expect(close).toHaveBeenCalled());
  });
});
