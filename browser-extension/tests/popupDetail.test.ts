// @vitest-environment jsdom

import { afterEach, beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry,
  fakeBackground,
  installChrome,
  keydown,
  mountPopupDom,
  unlockedSession,
} from './popupHarness';

const alice = entry('uuid-alice', { title: 'Example', username: 'alice@example.com', hasTotp: true });

let fake: ReturnType<typeof fakeBackground>;
let close: ReturnType<typeof vi.fn>;
let writeText: ReturnType<typeof vi.fn>;
let totpCalls = 0;

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession(),
    home: { site: 'example.com', forSite: [alice], favorites: [], recent: [] },
    secrets: (uuid, fields) => {
      if (fields.includes('totp') && fields.length === 1) {
        totpCalls += 1;
        return { uuid, totp: '654321', totpPeriod: 30, totpRemaining: 30 };
      }
      return {
        uuid,
        username: 'alice@example.com',
        password: 'fixture-password',
        totp: '123456',
        totpPeriod: 30,
        totpRemaining: 1,
        notes: 'fixture note',
      };
    },
  });
  const installed = installChrome(fake);
  close = installed.close;
  writeText = installed.writeText;
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('.row')).toBeTruthy());
});

afterEach(() => {
  vi.useRealTimers();
});

async function openDetail(): Promise<void> {
  const box = document.querySelector<HTMLInputElement>('#popup-search')!;
  box.focus();
  keydown(box, { key: 'ArrowRight' });
  await vi.waitFor(() =>
    expect(document.querySelectorAll('.detail-field-copy')).toHaveLength(3),
  );
}

describe('popup detail view', () => {
  it('shows username, masked password, grouped code with ring, and collapsed notes', async () => {
    await openDetail();
    const detail = document.querySelector<HTMLElement>('#popup-detail')!;
    expect(detail.textContent).toContain('Example');
    expect(detail.querySelector('.detail-domain')?.textContent).toBe('example.com');

    const fields = [...detail.querySelectorAll<HTMLButtonElement>('.detail-field-copy')];
    const byLabel = (name: string) =>
      fields.find(f => f.getAttribute('aria-label')?.startsWith(name));
    expect(byLabel('Username')?.textContent).toContain('alice@example.com');
    expect(byLabel('Password')?.textContent).not.toContain('fixture-password');
    expect(byLabel('One-time code')?.textContent).toContain('123 456');
    expect(detail.querySelector('svg.ring-detail')).not.toBeNull();
    expect(detail.querySelector('svg.ring-detail')?.getAttribute('aria-label')).toContain('1 s');

    const notes = detail.querySelector<HTMLDetailsElement>('.detail-notes-box')!;
    expect(notes.open).toBe(false);
    expect(notes.textContent).toContain('fixture note');
    expect(fake.calls('secrets')).toContainEqual({
      type: 'secrets',
      uuid: 'uuid-alice',
      fields: ['username', 'password', 'totp', 'notes'],
    });
  });

  it('reveals and re-masks the password', async () => {
    const reveal = document.querySelector<HTMLButtonElement>('.detail-reveal')!;
    expect(reveal.getAttribute('aria-label')).toBe('Reveal password');
    reveal.click();
    expect(document.querySelector('.detail-password')?.textContent).toBe('fixture-password');
    expect(reveal.getAttribute('aria-pressed')).toBe('true');

    document.querySelector<HTMLButtonElement>('.detail-reveal')!.click();
    expect(document.querySelector('.detail-password')?.textContent).not.toBe('fixture-password');
  });

  it('copies each field on click and notes locally', async () => {
    const fields = [...document.querySelectorAll<HTMLButtonElement>('.detail-field-copy')];
    fields.find(f => f.getAttribute('aria-label')?.startsWith('Username'))!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'username' }),
    );
    fields.find(f => f.getAttribute('aria-label')?.startsWith('Password'))!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'password' }),
    );
    fields.find(f => f.getAttribute('aria-label')?.startsWith('One-time code'))!.click();
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-alice', field: 'totp' }),
    );

    document.querySelector<HTMLButtonElement>('.detail-notes-copy')!.click();
    await vi.waitFor(() => expect(writeText).toHaveBeenCalledWith('fixture note'));
  });

  it('refreshes the code through secrets when the countdown reaches zero', async () => {
    document.querySelector<HTMLButtonElement>('.detail-back')!.click();
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(true));
    vi.useFakeTimers();
    const box = document.querySelector<HTMLInputElement>('#popup-search')!;
    box.focus();
    keydown(box, { key: 'ArrowRight' });
    await vi.advanceTimersByTimeAsync(0);
    expect(document.querySelectorAll('.detail-field-copy')).toHaveLength(3);
    expect(document.querySelector('.detail-code')?.textContent).toBe('123 456');
    await vi.advanceTimersByTimeAsync(1000);
    expect(totpCalls).toBeGreaterThanOrEqual(1);
    expect(document.querySelector('.detail-code')?.textContent).toBe('654 321');
  });

  it('fills with the primary button and closes', async () => {
    close.mockClear();
    const fill = [...document.querySelectorAll<HTMLButtonElement>('button')].find(
      b => b.textContent === 'Fill',
    )!;
    fill.click();
    await vi.waitFor(() =>
      expect(fake.calls('fillTab')).toContainEqual({ type: 'fillTab', tabId: 7, uuid: 'uuid-alice', kind: 'login' }),
    );
    await vi.waitFor(() => expect(close).toHaveBeenCalled());
  });

  it('asks the desktop to open the item, then goes back', async () => {
    const open = [...document.querySelectorAll<HTMLButtonElement>('button')].find(
      b => b.textContent === 'Open in Qafl',
    )!;
    open.click();
    await vi.waitFor(() =>
      expect(fake.calls('openInQafl')).toContainEqual({ type: 'openInQafl', uuid: 'uuid-alice' }),
    );
    document.querySelector<HTMLButtonElement>('.detail-back')!.click();
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(true));
    expect(document.activeElement?.id).toBe('popup-search');
  });
});
