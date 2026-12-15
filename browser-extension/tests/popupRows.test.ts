// @vitest-environment jsdom

import { describe, expect, it, vi } from 'vitest';
import type { EntrySummary } from '../src/shared/contract';
import { mountRows, ROW_HEIGHT, VIRTUALIZE_AT } from '../src/popup/results';
import type { PopupEnv } from '../src/popup/kit';

function entry(i: number): EntrySummary {
  return {
    uuid: `uuid-${i}`,
    title: `Site ${i}`,
    username: `user${i}@example.com`,
    url: `https://site${i}.example.com/`,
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
  language: 'en',
  rtl: false,
  tabId: 1,
  tabUrl: '',
  toast: () => {},
  copyField: async () => {},
  copyText: async () => {},
  copyPlainText: async () => {},
  fillEntry: async () => {},
  openAndFill: async () => {},
  forThisSite: () => true,
  fillGenerated: async () => {},
  openInQafl: async () => {},
  openOptions: () => {},
  openSaveForm: () => {},
  closeRightPane: () => {},
  refreshSession: async () => {},
  connect: async () => {},
  unlock: async () => {},
  lock: async () => {},
  persistGenerator: () => {},
} as unknown as PopupEnv;

describe('row list rendering', () => {
  it('renders every row at or below the virtualization threshold with 32 px host tiles', () => {
    const scroll = document.createElement('div');
    const container = document.createElement('div');
    scroll.append(container);
    document.body.append(scroll);
    const entries = Array.from({ length: VIRTUALIZE_AT }, (_, i) => entry(i));
    mountRows(container, scroll, entries, 0, 0, env, { onSelect: vi.fn() });
    expect(container.querySelectorAll('.row')).toHaveLength(VIRTUALIZE_AT);
    expect(container.querySelector('.v-spacer')).toBeNull();
    const tile = container.querySelector<HTMLElement>('.row .site-tile-sm')!;
    expect(tile.textContent).toBe('S');
    expect(tile.className).toMatch(/\btint-[0-5]\b/);
  });

  it('virtualises beyond the threshold with spacers keeping true 52 px row positions', () => {
    const scroll = document.createElement('div');
    const container = document.createElement('div');
    scroll.append(container);
    document.body.append(scroll);
    const entries = Array.from({ length: 60 }, (_, i) => entry(i));
    mountRows(container, scroll, entries, 0, 0, env, { onSelect: vi.fn() });
    const rendered = container.querySelectorAll('.row');
    expect(rendered.length).toBeLessThan(60);
    expect(rendered.length).toBeGreaterThan(0);
    const spacers = [...container.querySelectorAll<HTMLElement>('.v-spacer')];
    const total = spacers.reduce((sum, s) => sum + Number.parseInt(s.style.height, 10), 0);
    expect(total + rendered.length * ROW_HEIGHT).toBe(60 * ROW_HEIGHT);
  });
});

describe('row list keyboard and scrolling', () => {
  it('ensureVisible scrolls a short list to the highlighted row', () => {
    const scroll = document.createElement('div');
    const container = document.createElement('div');
    scroll.append(container);
    document.body.append(scroll);
    Object.defineProperty(scroll, 'clientHeight', { configurable: true, value: 100 });
    const entries = Array.from({ length: 10 }, (_, i) => entry(i));
    const mounted = mountRows(container, scroll, entries, 0, 0, env, { onSelect: vi.fn() });
    container.querySelectorAll<HTMLElement>('.row').forEach((row, i) => {
      vi.spyOn(row, 'getBoundingClientRect').mockReturnValue(new DOMRect(0, i * ROW_HEIGHT - scroll.scrollTop, 288, ROW_HEIGHT));
    });
    vi.spyOn(scroll, 'getBoundingClientRect').mockReturnValue(new DOMRect(0, 0, 288, 100));
    mounted.ensureVisible(6);
    expect(scroll.scrollTop).toBe(6 * ROW_HEIGHT + ROW_HEIGHT - 100);
  });

  it('setSelected moves the highlight and roving tabindex on existing rows without rebuilding', () => {
    const scroll = document.createElement('div');
    const container = document.createElement('div');
    scroll.append(container);
    document.body.append(scroll);
    const entries = Array.from({ length: 5 }, (_, i) => entry(i));
    const mounted = mountRows(container, scroll, entries, 0, 0, env, { onSelect: vi.fn() });
    const rows = [...container.querySelectorAll<HTMLElement>('.row')];
    expect(rows.map(r => r.tabIndex)).toEqual([0, -1, -1, -1, -1]);
    mounted.setSelected(3);
    expect([...container.querySelectorAll('.row')]).toEqual(rows);
    expect(rows.map(row => row.dataset.selected)).toEqual(['false', 'false', 'false', 'true', 'false']);
    expect(rows.map(r => r.tabIndex)).toEqual([-1, -1, -1, 0, -1]);
    expect(rows[3].getAttribute('aria-selected')).toBe('true');
  });

  it('a long list removes its scroll listener when it is replaced', () => {
    const scroll = document.createElement('div');
    const container = document.createElement('div');
    scroll.append(container);
    document.body.append(scroll);
    const remove = vi.spyOn(scroll, 'removeEventListener');
    const entries = Array.from({ length: 80 }, (_, i) => entry(i));
    const mounted = mountRows(container, scroll, entries, 0, 0, env, { onSelect: vi.fn() });
    mounted.destroy();
    expect(remove).toHaveBeenCalledWith('scroll', expect.any(Function));
  });

  it('an untitled row with no URL is announced by its account name', () => {
    const scroll = document.createElement('div');
    const container = document.createElement('div');
    scroll.append(container);
    document.body.append(scroll);
    mountRows(container, scroll, [{ ...entry(1), title: '', url: '' }], 0, 0, env, { onSelect: vi.fn() });
    expect(container.querySelector('.row')!.getAttribute('aria-label')).toMatch(/^user1@example\.com/);
  });
});
