// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import type { EntrySummary } from '../shared/contract';
import { displayHost, el, icon, nameOf, savedText, siteTile, siteTyped, type PopupEnv } from './kit';

/** A row and the 2 px cut under it (--row-h-menu in tokens.css). */
export const ROW_HEIGHT = 56;
/** Rows are virtualised only beyond this count; search returns at most 50. */
export const VIRTUALIZE_AT = 50;

export interface RowHandlers {
  /** A press on a row: its details. */
  onSelect(index: number): void;
  onActivate?(entry: EntrySummary): void;
  onCreateQuery?(query: string): void;
}

export function rowElement(
  entry: EntrySummary, globalIndex: number, selected: boolean, env: PopupEnv, handlers: RowHandlers,
): HTMLElement {
  const host = displayHost(entry.url);
  const title = nameOf(entry);
  const subtitle = entry.username || host;

  const row = el('div', 'row');
  row.id = `popup-row-${globalIndex}`;
  row.dataset.uuid = entry.uuid;
  row.dataset.index = String(globalIndex);
  row.dataset.selected = String(selected);
  row.tabIndex = selected ? 0 : -1;
  row.setAttribute('role', 'option');
  row.setAttribute('aria-selected', String(selected));
  row.setAttribute('aria-label',
    [title, subtitle !== title ? subtitle : '', ...(entry.expired ? [env.t('expired')] : [])].filter(Boolean).join(', '));

  const text = el('div', 'row-text', savedText('span', 'row-title', 'auto', title));
  if (subtitle && subtitle !== title) text.append(savedText('span', 'row-username', 'ltr', el('bdi', 'tech', subtitle)));
  // What Enter does with it: fill this page, or open its own site and sign in there.
  const hint = el('span', 'row-hint', env.t(env.forThisSite(entry) ? 'fillShort' : 'openShort'), el('kbd', '', '↵'));
  const go = icon('chevron', 16);
  go.classList.add('row-go', 'mirror');
  row.append(siteTile(entry, 'sm'), text);
  if (entry.expired) row.append(el('span', 'row-expired', env.t('expired')));
  row.append(hint, go);
  row.addEventListener('click', () => handlers.onSelect(globalIndex));
  row.addEventListener('dblclick', () => handlers.onActivate?.(entry));
  return row;
}

const scrollCleanups = new WeakMap<HTMLElement, () => void>();

export interface MountedRows {
  ensureVisible(globalIndex: number): void;
  setSelected(globalIndex: number): void;
  destroy(): void;
}

/**
 * Renders rows into container. At most VIRTUALIZE_AT rows render directly;
 * beyond that only the window around the scroll position is rendered between
 * two spacers whose heights keep positions true.
 */
export function mountRows(
  container: HTMLElement,
  scrollEl: HTMLElement,
  entries: readonly EntrySummary[],
  offset: number,
  selected: number,
  env: PopupEnv,
  handlers: RowHandlers,
): MountedRows {
  scrollCleanups.get(container)?.();
  scrollCleanups.delete(container);
  let active = selected;
  const makeRow = (entry: EntrySummary, localIndex: number) =>
    rowElement(entry, offset + localIndex, offset + localIndex === active, env, handlers);

  const setSelected = (nextSelected: number) => {
    const prev = active;
    active = nextSelected;
    if (prev === nextSelected) return;
    if (prev >= offset && prev < offset + entries.length) {
      const prevRow = container.querySelector<HTMLElement>(`#popup-row-${prev}`);
      if (prevRow) {
        prevRow.dataset.selected = 'false';
        prevRow.setAttribute('aria-selected', 'false');
        prevRow.tabIndex = -1;
      }
    }
    if (nextSelected >= offset && nextSelected < offset + entries.length) {
      const nextRow = container.querySelector<HTMLElement>(`#popup-row-${nextSelected}`);
      if (nextRow) {
        nextRow.dataset.selected = 'true';
        nextRow.setAttribute('aria-selected', 'true');
        nextRow.tabIndex = 0;
      }
    }
  };

  if (entries.length <= VIRTUALIZE_AT) {
    container.replaceChildren(...entries.map((entry, i) => makeRow(entry, i)));
    return {
      ensureVisible(globalIndex: number) {
        const local = globalIndex - offset;
        if (local < 0 || local >= entries.length) return;
        const row = container.querySelector<HTMLElement>(`#popup-row-${globalIndex}`);
        if (!row) return;
        const rowRect = row.getBoundingClientRect();
        const scrollRect = scrollEl.getBoundingClientRect();
        const viewHeight = scrollEl.clientHeight || 400;
        const rowHeight = rowRect.height || ROW_HEIGHT;
        const hasGeometry = rowRect.height > 0 || rowRect.top !== 0 || scrollRect.top !== 0;
        const rowTop = hasGeometry
          ? rowRect.top - scrollRect.top + scrollEl.scrollTop
          : (row.offsetTop || local * ROW_HEIGHT);
        const viewTop = scrollEl.scrollTop;
        if (rowTop < viewTop) scrollEl.scrollTop = rowTop;
        else if (rowTop + rowHeight > viewTop + viewHeight) {
          scrollEl.scrollTop = rowTop + rowHeight - viewHeight;
        }
      },
      setSelected,
      destroy() {},
    };
  }

  let rafPending = false;
  let rafId = 0;
  const renderWindow = () => {
    const viewport = scrollEl.clientHeight || 400;
    const containerRect = container.getBoundingClientRect();
    const scrollRect = scrollEl.getBoundingClientRect();
    const relTop = Math.max(0, containerRect.top - scrollRect.top + scrollEl.scrollTop);
    const start = Math.max(0, Math.floor((scrollEl.scrollTop - relTop) / ROW_HEIGHT) - 4);
    const end = Math.min(entries.length, start + Math.ceil(viewport / ROW_HEIGHT) + 8);
    const topSpacer = el('div', 'v-spacer');
    topSpacer.style.height = `${start * ROW_HEIGHT}px`;
    const bottomSpacer = el('div', 'v-spacer');
    bottomSpacer.style.height = `${(entries.length - end) * ROW_HEIGHT}px`;
    container.replaceChildren(
      topSpacer,
      ...entries.slice(start, end).map((entry, i) => makeRow(entry, start + i)),
      bottomSpacer,
    );
  };
  renderWindow();
  const onScroll = () => {
    if (rafPending) return;
    rafPending = true;
    const schedule = typeof requestAnimationFrame === 'function'
      ? requestAnimationFrame
      : (cb: FrameRequestCallback) => setTimeout(() => cb(0), 0) as unknown as number;
    rafId = schedule(() => {
      rafPending = false;
      renderWindow();
    });
  };
  scrollEl.addEventListener('scroll', onScroll, { passive: true });
  const cleanup = () => {
    scrollEl.removeEventListener('scroll', onScroll);
    if (rafPending && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(rafId);
    rafPending = false;
    scrollCleanups.delete(container);
  };
  scrollCleanups.set(container, cleanup);

  return {
    ensureVisible(globalIndex: number) {
      const local = globalIndex - offset;
      if (local < 0 || local >= entries.length) return;
      const containerRect = container.getBoundingClientRect();
      const scrollRect = scrollEl.getBoundingClientRect();
      const relTop = containerRect.top - scrollRect.top + scrollEl.scrollTop;
      const rowTop = relTop + local * ROW_HEIGHT;
      const viewTop = scrollEl.scrollTop;
      const viewBottom = viewTop + (scrollEl.clientHeight || 400);
      if (rowTop < viewTop) scrollEl.scrollTop = rowTop;
      else if (rowTop + ROW_HEIGHT > viewBottom) {
        scrollEl.scrollTop = rowTop + ROW_HEIGHT - (scrollEl.clientHeight || 400);
      }
      renderWindow();
    },
    setSelected,
    destroy: cleanup,
  };
}

/** What matches the words in the search box, over the whole vault. */
export function renderResults(
  container: HTMLElement,
  scrollEl: HTMLElement,
  entries: readonly EntrySummary[],
  selected: number,
  env: PopupEnv,
  handlers: RowHandlers,
  query = '',
  /** What was searched instead, when only the other keyboard layout found something. */
  other?: string,
): MountedRows {
  container.className = 'results-list';
  const words = query.trim();
  if (!entries.length) {
    const create = el('button', 'quiet create-query-btn', icon('plus', 16),
      siteTyped(words) ? env.t('createQuery', { query: siteTyped(words) }) : env.t('newItem'));
    create.type = 'button';
    create.addEventListener('click', () => handlers.onCreateQuery?.(words));
    container.replaceChildren(el('div', 'empty-state no-results',
      el('h2', 'no-results-text', env.t('noMatchTitle', { query: words })), el('p', '', env.t('noMatchBody')), create));
    return { ensureVisible() {}, setSelected() {}, destroy() {} };
  }
  const rows = el('div', 'rows group');
  rows.id = 'popup-results';
  rows.setAttribute('role', 'listbox');
  rows.setAttribute('aria-label', env.t('vault'));
  container.replaceChildren(
    ...(other ? [el('p', 'other-layout', env.t('otherLayout', { query: words, other }))] : []), rows);
  return mountRows(rows, scrollEl, entries, 0, selected, env, handlers);
}
