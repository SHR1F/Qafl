// @vitest-environment jsdom

import { describe, expect, it, vi } from 'vitest';
import type { EntrySummary } from '../src/shared/contract';
import { mountRows, tickRowRings, VIRTUALIZE_AT } from '../src/popup/results';
import type { PopupEnv } from '../src/popup/kit';

function entry(i: number): EntrySummary {
  return {
    uuid: `uuid-${i}`,
    title: `Site ${i}`,
    username: `user${i}@example.com`,
    url: 'https://example.com/',
    group: 'Browser',
    database: 'Main',
    hasTotp: i === 2,
    hasPasskey: false,
    favorite: false,
    expired: false,
  };
}

const env = {
  t: (key: string) => (key === 'expired' ? 'Expired' : key),
  rtl: false,
  tabId: 1,
  tabUrl: '',
  toast: () => {},
  copyField: async () => {},
  fillEntry: async () => {},
  fillGenerated: async () => {},
  openDetail: () => {},
  closeDetail: () => {},
  refreshSession: async () => {},
  connect: async () => {},
  unlock: async () => {},
  persistGenerator: () => {},
} as unknown as PopupEnv;

describe('row list rendering', () => {
  it('renders every row at or below the virtualization threshold', () => {
    const scroll = document.createElement('div');
    const container = document.createElement('div');
    scroll.append(container);
    document.body.append(scroll);
    const entries = Array.from({ length: VIRTUALIZE_AT }, (_, i) => entry(i));
    mountRows(container, scroll, entries, 0, 0, env, { onSelect: vi.fn(), onOpen: vi.fn() });
    expect(container.querySelectorAll('.row')).toHaveLength(VIRTUALIZE_AT);
    expect(container.querySelector('.v-spacer')).toBeNull();
  });

  it('virtualises beyond the threshold with spacers keeping true positions', () => {
    const scroll = document.createElement('div');
    const container = document.createElement('div');
    scroll.append(container);
    document.body.append(scroll);
    const entries = Array.from({ length: 60 }, (_, i) => entry(i));
    mountRows(container, scroll, entries, 0, 0, env, { onSelect: vi.fn(), onOpen: vi.fn() });
    const rendered = container.querySelectorAll('.row');
    expect(rendered.length).toBeLessThan(60);
    expect(rendered.length).toBeGreaterThan(0);
    const spacers = [...container.querySelectorAll<HTMLElement>('.v-spacer')];
    const total = spacers.reduce((sum, s) => sum + Number.parseInt(s.style.height, 10), 0);
    expect(total + rendered.length * 52).toBe(60 * 52);
    tickRowRings(container);
    expect(container.querySelector('.row-totp svg.ring')).toBeTruthy();
  });
});
