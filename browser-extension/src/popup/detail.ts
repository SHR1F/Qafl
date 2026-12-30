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

import { request, type EntrySummary } from '../shared/contract';
import { digitsMoment, codeCells } from '../shared/motion';
import { openableUrl } from '../shared/url';
import { note } from './home';
import {
  copyBadge, countdownRing, displayHost, el, formatDate, icon, nameOf, passwordStrength, showCopied, siteTile,
  strengthLabel, type CopyField, type PopupEnv,
} from './kit';
import { watchCode } from './totp';

type EntryWithTimestamp = EntrySummary & { lastModified?: string; updatedAt?: string };

const MASKED_PASSWORD = '••••••••••••';

/**
 * One item, from what is already in memory. Secrets are asked for only when they are needed:
 * the code while it is on show, the password for the eye, notes when they are opened.
 * Returns what stops its timers.
 */
export function renderDetail(container: HTMLElement, entry: EntrySummary, env: PopupEnv): () => void {
  let disposed = false;
  const stops: (() => void)[] = [];
  container.className = 'pane detail-pane';
  const title = nameOf(entry);
  container.setAttribute('aria-label', title);
  const safeHref = openableUrl(entry.url);
  const host = displayHost(entry.url);

  // --- Who it is, and the one thing to do with it
  const fill = el('button', 'primary detail-fill', env.t(env.forThisSite(entry) ? 'fillPage' : 'openAndFill'));
  fill.type = 'button';
  fill.addEventListener('click', () => {
    void env.fillEntry(entry, 'login').catch(() => env.toast(env.t('fillError'), true));
  });
  const edit = el('button', 'quiet icon-button', icon('edit', 17));
  edit.type = 'button';
  edit.id = 'detail-open-qafl';
  edit.setAttribute('aria-label', env.t('openInQafl'));
  edit.title = env.t('openInQafl');
  edit.addEventListener('click', () => void env.openInQafl(entry.uuid));

  const names = el('div', 'detail-names', el('h2', 'detail-title', title));
  if (safeHref && host) {
    const link = el('a', 'detail-host', el('bdi', 'tech', host));
    link.href = safeHref;
    link.target = '_blank';
    link.rel = 'noopener noreferrer';
    link.setAttribute('aria-label', env.t('openWebsite', { host }));
    names.append(link);
  } else if (host) names.append(el('span', 'detail-host', el('bdi', 'tech', host)));
  const head = el('div', 'detail-head', siteTile(entry, 'lg'), names, el('div', 'detail-actions', fill, edit));

  // --- Its values: a row copies what it shows
  const fields = el('div', 'group detail-fields');
  const copyRow = (field: CopyField, label: string, value: HTMLElement, ...end: Node[]) => {
    const button = el('button', 'detail-copy',
      el('span', 'detail-text', el('span', 'detail-label', label), value), ...end, copyBadge());
    button.type = 'button';
    button.dataset.field = field;
    button.setAttribute('aria-label', env.t('copyFieldAction', { label }));
    button.addEventListener('click', () => {
      // Dragging over a value selects it; that is not a press.
      if (window.getSelection()?.toString()) return;
      void env.copyField(entry, field)
        .then(() => showCopied(button))
        .catch(() => env.toast(env.t('copyError'), true));
    });
    const row = el('div', 'detail-row', button);
    fields.append(row);
    return row;
  };

  if (entry.username) copyRow('username', env.t('username'), el('bdi', 'detail-value tech', entry.username));

  const password = el('bdi', 'detail-value detail-password tech', MASKED_PASSWORD);
  const strength = el('span', 'detail-strength');
  strength.hidden = true;
  const passwordRow = copyRow('password', env.t('password'), password, strength);
  const reveal = el('button', 'ghost icon-button detail-reveal');
  reveal.type = 'button';
  const paintReveal = (shown: boolean) => {
    const label = env.t(shown ? 'hidePassword' : 'revealPassword');
    reveal.setAttribute('aria-label', label);
    reveal.setAttribute('aria-pressed', String(shown));
    reveal.title = label;
    reveal.replaceChildren(icon(shown ? 'eyeOff' : 'eye', 17));
  };
  paintReveal(false);
  let shown = false;
  reveal.addEventListener('click', () => {
    if (disposed || reveal.disabled) return;
    if (shown) {
      shown = false;
      password.textContent = MASKED_PASSWORD;
      strength.hidden = true;
      paintReveal(false);
      return;
    }
    reveal.disabled = true;
    void request('secrets', { uuid: entry.uuid, fields: ['password'] })
      .then(secrets => {
        if (disposed) return;
        if (secrets.password === undefined) throw new Error('No password');
        shown = true;
        password.textContent = secrets.password;
        const { level } = passwordStrength(secrets.password);
        strength.dataset.level = level;
        strength.textContent = strengthLabel(level, env.t);
        strength.hidden = false;
        paintReveal(true);
      })
      .catch(() => {
        if (!disposed) env.toast(env.t('itemError'), true);
      })
      .finally(() => {
        if (!disposed) reveal.disabled = false;
      });
  });
  passwordRow.append(reveal);

  if (entry.hasTotp) {
    const ring = countdownRing(18);
    ring.svg.classList.add('ring-detail');
    const code = el('bdi', 'detail-value detail-code tech', '••• •••');
    copyRow('totp', env.t('oneTimeCode'), code, ring.svg);
    stops.push(watchCode(entry.uuid, state => {
      if (disposed) return;
      if (state.code && code.textContent !== state.code) {
        code.replaceChildren(...codeCells(state.code));
        if (state.fresh) digitsMoment(code);
      }
      ring.set(state.remaining, state.period);
      ring.svg.setAttribute('role', 'img');
      ring.svg.setAttribute('aria-label', env.t('codeRefreshesIn', { seconds: Math.max(0, state.remaining) }));
    }));
  }

  if (safeHref && host) {
    const button = el('button', 'detail-copy detail-copy-website',
      el('span', 'detail-text', el('span', 'detail-label', env.t('website')), el('bdi', 'detail-value tech', host)),
      copyBadge());
    button.type = 'button';
    button.setAttribute('aria-label', env.t('copyWebsite'));
    button.addEventListener('click', () => {
      if (window.getSelection()?.toString()) return;
      void env.copyPlainText(safeHref, env.t('websiteCopied')).then(() => showCopied(button));
    });
    fields.append(el('div', 'detail-row', button));
  }

  // --- Notes, asked for only when opened and dropped again when closed
  const chevron = icon('chevron', 16);
  chevron.classList.add('disclosure-chevron', 'mirror');
  const notesBody = el('div', 'detail-notes-body');
  const notes = el('details', 'detail-notes-box',
    el('summary', 'line', el('span', 'line-text', env.t('notes')), chevron), notesBody);
  const say = (text: string) => notesBody.replaceChildren(el('p', 'detail-notes-empty', text));
  let asking = false;
  notes.addEventListener('toggle', () => {
    if (!notes.open) {
      notesBody.replaceChildren();
      return;
    }
    if (asking || disposed) return;
    asking = true;
    say(env.t('loading'));
    void request('secrets', { uuid: entry.uuid, fields: ['notes'] })
      .then(secrets => {
        if (disposed || !notes.open) return;
        const text = secrets.notes?.trim() ? secrets.notes : '';
        if (!text) {
          say(env.t('noNotes'));
          return;
        }
        const copy = el('button', 'detail-notes-copy', el('span', 'detail-notes-text', text), copyBadge());
        copy.type = 'button';
        copy.setAttribute('aria-label', env.t('copyFieldAction', { label: env.t('notes') }));
        copy.addEventListener('click', () => {
          if (window.getSelection()?.toString()) return;
          void env.copyText(text, 'notes')
            .then(() => showCopied(copy))
            .catch(() => env.toast(env.t('copyError'), true));
        });
        notesBody.replaceChildren(copy);
      })
      .catch(() => {
        if (!disposed && notes.open) say(env.t('itemError'));
      })
      .finally(() => {
        asking = false;
      });
  });

  // --- Where it lives and when it changed, in one quiet line
  const withDates = entry as EntryWithTimestamp;
  const edited = formatDate(withDates.lastModified ?? withDates.updatedAt, env.language);
  const place = entry.group.trim() || entry.database.trim();
  const facts = el('ul', 'detail-facts');
  if (place) facts.append(el('li', '', icon('folder', 15), env.t('inGroup', { group: place })));
  if (edited) facts.append(el('li', 'detail-edited', icon('clock', 15), env.t('lastEdited', { date: edited })));
  if (entry.hasPasskey) facts.append(el('li', '', icon('passkey', 15), env.t('passkeySaved')));

  const body = el('div', 'pane-scroll', head);
  if (entry.expired) body.append(note('note-warn', 'warn', env.t('expiredTitle'), env.t('expiredBody')));
  body.append(fields, el('div', 'group', notes));
  if (facts.childElementCount) body.append(facts);
  container.replaceChildren(body);

  return () => {
    disposed = true;
    for (const stop of stops) stop();
  };
}
